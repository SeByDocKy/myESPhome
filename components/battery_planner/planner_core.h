#pragma once
// Dynamic-programming battery planner: pure C++, no ESPHome dependency, single precision
// (the ESP32 FPU is single precision), so it can be unit-tested and compared with the Python
// simulator on a PC. Port of mpc_core.cpp (simulator) with the same model and conventions:
//   power in kW, energy in kWh, prices in EUR/kWh, grid power > 0 = import,
//   battery power > 0 = charge, < 0 = discharge.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace esphome {
namespace battery_planner {

struct PlannerParams {
  float capacity_kwh = 5.0f;     // present usable capacity (nominal x state of health)
  float p_max_c_kw = 2.4f;       // max charge power (AC side)
  float p_max_d_kw = 2.4f;       // max discharge power (AC side)
  float soc_min = 0.10f;
  float soc_max = 1.0f;
  float dt_h = 0.25f;            // step (h)
  float wear_cost = 0.02f;       // EUR per kWh through the battery (charge + discharge)
  float export_price_factor = 0.0f;  // value of an exported kWh, as a fraction of the price
  float terminal_value = 0.10f;  // EUR per kWh stored above soc_min at the end of the horizon
  float standby_w = 25.0f;       // battery own consumption
  float eta_c_min = 0.72f, eta_c_span = 0.22f;  // charge efficiency  = min + span * (P/Pmax)^exp
  float eta_d_min = 0.70f, eta_d_span = 0.23f;  // discharge efficiency
  float eta_exp = 0.35f;
  int horizon = 96;              // steps
  int n_soc = 61;                // SoC grid points
  int n_levels = 9;              // power levels per direction (excluding 0)+1: actions = 2*n_levels-1
};

// Self-consumption (no plan): the battery follows the measured household balance. Surplus PV charges it,
// a deficit is covered by discharging, never both. Powers in kW; load and pv >= 0, c and d >= 0.
inline void self_consumption_power(float load_kw, float pv_kw, float p_max_c_kw, float p_max_d_kw, float &c,
                                   float &d) {
  const float net = load_kw - pv_kw;  // > 0 = deficit, < 0 = surplus
  c = net < 0 ? std::min(-net, p_max_c_kw) : 0.0f;
  d = net > 0 ? std::min(net, p_max_d_kw) : 0.0f;
}

class Planner {
 public:
  // (Re)builds the transition tables; call again when a parameter or the capacity changes.
  void configure(const PlannerParams &p) {
    p_ = p;
    ns_ = std::max(3, std::min(p.n_soc, 255));
    nl_ = std::max(2, std::min(p.n_levels, 100));
    nu_ = 2 * nl_ - 1;
    H_ = std::max(1, p.horizon);
    grid_.resize(ns_);
    for (int i = 0; i < ns_; i++) grid_[i] = p.soc_min + i * (p.soc_max - p.soc_min) / (ns_ - 1);
    pc_.assign(nu_, 0.f);
    pd_.assign(nu_, 0.f);
    etc_.assign(nu_, 1.f);
    etd_.assign(nu_, 1.f);
    for (int i = 0; i < nu_; i++) {
      if (i >= 1 && i < nl_) pc_[i] = i * p.p_max_c_kw / (nl_ - 1);
      if (i >= nl_) pd_[i] = (i - nl_ + 1) * p.p_max_d_kw / (nl_ - 1);
      etc_[i] = eta_c(pc_[i]);
      etd_[i] = eta_d(pd_[i]);
    }
    const size_t n = static_cast<size_t>(ns_) * nu_;
    w_.assign(n, 0.f);
    support_.assign(n, 0.f);
    ix_.assign(n, 0);
    bad_.assign(n, 0);
    V_.assign(ns_, 0.f);
    Vn_.assign(ns_, 0.f);
    stage_.assign(nu_, 0.f);
    policy_.assign(static_cast<size_t>(H_) * ns_, 0);
    const float sb = p.standby_w / 1000.0f;
    const float e = std::max(p.capacity_kwh, 0.01f);
    for (int s = 0; s < ns_; s++)
      for (int u = 0; u < nu_; u++) {
        const size_t k = static_cast<size_t>(s) * nu_ + u;
        const float r = grid_[s] + (p.dt_h / e) * (etc_[u] * pc_[u] - pd_[u] / etd_[u] - sb);
        bad_[k] = !(r >= p.soc_min - 1e-6f && r <= p.soc_max + 1e-6f);
        if (u == 0 && r < p.soc_min) {  // idle stays allowed: the grid covers the standby
          bad_[k] = 0;
          support_[k] = (p.soc_min - r) * e / p.dt_h;
        }
        const float c = std::min(std::max(r, p.soc_min), p.soc_max);
        int j = 0;
        while (j < ns_ - 2 && grid_[j + 1] <= c) ++j;
        ix_[k] = static_cast<uint8_t>(j);
        w_[k] = (c - grid_[j]) / (grid_[j + 1] - grid_[j]);
      }
    configured_ = true;
  }

  bool configured() const { return configured_; }
  int horizon() const { return H_; }
  const PlannerParams &params() const { return p_; }

  // load, pv in kW and price in EUR/kWh, each with horizon() values (step 0 = now).
  // Returns the index of the best action for step 0; fills the planned trajectory.
  int plan(float soc, const float *load, const float *pv, const float *price) {
    const float e = std::max(p_.capacity_kwh, 0.01f);
    for (int s = 0; s < ns_; s++) Vn_[s] = -p_.terminal_value * e * (grid_[s] - p_.soc_min);
    for (int t = H_ - 1; t >= 0; --t) {
      const float net = load[t] - pv[t];
      for (int u = 0; u < nu_; u++) {
        const float g = net + pc_[u] - pd_[u];
        const float pr = g >= 0 ? price[t] : p_.export_price_factor * price[t];
        stage_[u] = pr * g * p_.dt_h + p_.wear_cost * (pc_[u] + pd_[u]) * p_.dt_h;
      }
      uint8_t *pol = policy_.data() + static_cast<size_t>(t) * ns_;
      for (int s = 0; s < ns_; s++) {
        float best = 1e30f;
        int bu = 0;
        const size_t base = static_cast<size_t>(s) * nu_;
        for (int u = 0; u < nu_; u++) {
          const size_t k = base + u;
          const int j = ix_[k];
          const float v = stage_[u] + Vn_[j] + w_[k] * (Vn_[j + 1] - Vn_[j]) + (bad_[k] ? 1e6f : 0.f) +
                          price[t] * support_[k] * p_.dt_h;
          if (v < best) {
            best = v;
            bu = u;
          }
        }
        V_[s] = best;
        pol[s] = static_cast<uint8_t>(bu);
      }
      Vn_.swap(V_);
    }
    const int s0 = nearest_(soc);
    expected_cost_ = Vn_[s0];  // Vn_ now holds step 0 (swap at the end of the loop)
    // forward roll-out of the policy from the measured SoC
    plan_kw_.assign(H_, 0.f);
    soc_traj_.assign(H_ + 1, soc);
    float x = soc;
    const float sb = p_.standby_w / 1000.0f;
    for (int t = 0; t < H_; t++) {
      const int u = policy_[static_cast<size_t>(t) * ns_ + nearest_(x)];
      plan_kw_[t] = pc_[u] - pd_[u];
      const float r = x + (p_.dt_h / e) * (etc_[u] * pc_[u] - pd_[u] / etd_[u] - sb);
      x = std::min(std::max(r, p_.soc_min), p_.soc_max);
      soc_traj_[t + 1] = x;
    }
    return policy_[static_cast<size_t>(0) * ns_ + s0];
  }

  float charge_kw(int u) const { return pc_[u]; }
  float discharge_kw(int u) const { return pd_[u]; }
  // Planned battery power per step (kW, > 0 = charge) and SoC trajectory (H+1 values), after plan()
  const std::vector<float> &plan_kw() const { return plan_kw_; }
  const std::vector<float> &soc_trajectory() const { return soc_traj_; }
  // Expected cost over the horizon (EUR), terminal value of the stored energy included
  float expected_cost() const { return expected_cost_; }

 private:
  float eta_c(float kw) const {
    return p_.eta_c_min + p_.eta_c_span * std::pow(std::min(std::max(kw / p_.p_max_c_kw, 0.f), 1.f), p_.eta_exp);
  }
  float eta_d(float kw) const {
    return p_.eta_d_min + p_.eta_d_span * std::pow(std::min(std::max(kw / p_.p_max_d_kw, 0.f), 1.f), p_.eta_exp);
  }
  int nearest_(float soc) const {
    int si = 0;
    float d = std::fabs(grid_[0] - soc);
    for (int s = 1; s < ns_; s++) {
      const float ds = std::fabs(grid_[s] - soc);
      if (ds < d) {
        d = ds;
        si = s;
      }
    }
    return si;
  }

  PlannerParams p_;
  bool configured_{false};
  int ns_{0}, nl_{0}, nu_{0}, H_{0};
  float expected_cost_{0};
  std::vector<float> grid_, pc_, pd_, etc_, etd_, w_, support_, V_, Vn_, stage_, plan_kw_, soc_traj_;
  std::vector<uint8_t> ix_, bad_, policy_;
};

}  // namespace battery_planner
}  // namespace esphome
