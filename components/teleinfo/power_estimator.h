#pragma once

// Active power / cos(phi) estimation from the data a Linky really provides
// (apparent power in VA and the active energy index in Wh).
//
// This header is deliberately free of any ESPHome dependency so that it can be
// compiled and unit-tested on a host machine (see tests/ at the root of the package).
//
// A consumer Linky never publishes the instantaneous *active* power. Two estimators are
// provided, both fed once per TIC frame (~1 s):
//
//  1. "cosphi" estimator (P = S x cos(phi)). cos(phi) is estimated from the ratio
//     between the active energy increments (delta Wh) and the apparent energy integrated
//     over the same time (delta VAh). The result is smoothed per load level ("pages" of
//     apparent power) so that the estimate is meaningful again right after a load step.
//     The idea comes from the Tasmota teleinfo driver by Nicolas Bernaerts; this is an
//     independent re-implementation of the principle (not a copy of the code).
//
//  3. "fusion" estimator (signed): complementary filter. The mean level comes from the edge
//     estimator (slow but unbiased), the fast variations come from the apparent power S
//     (fast but with an unknown cos(phi)), scaled by the observed S/P ratio. On a consumer
//     meter SINSTS drops to 0 when the installation injects, which gives the sign: the
//     output is then a fixed negative value.
//
//  2. "edge" estimator: each time the Wh index increments, the elapsed time since the
//     previous increment gives the mean active power over that interval:
//     P = k x 3600 / dt. It does not need the apparent power at all, but its resolution
//     is limited by the 1 Wh quantisation (a 100 W load increments every 36 s).

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace esphome::teleinfo {

class PowerEstimator {
 public:
  static constexpr uint8_t PAGES = 20;
  static constexpr uint8_t MAX_SAMPLES = 12;
  static constexpr uint8_t PERIOD_HISTORY = 16;
  // A frame period longer than this means the link was down: the accumulators are reset.
  // Shorter gaps (a few lost frames) are bridged: the apparent power is held over the gap
  static constexpr uint32_t MAX_FRAME_PERIOD_MS = 60000;
  // Periods up to this value are regular frames and feed the period average
  static constexpr uint32_t NORMAL_FRAME_PERIOD_MS = 3000;
  // Edge estimator: minimum time span of the energy window and number of edges remembered
  static constexpr uint32_t EDGE_MIN_WINDOW_MS = 20000;
  static constexpr uint8_t EDGE_EVENTS = 64;
  // More than this many Wh in one frame is not physical for a residential meter
  static constexpr int64_t MAX_ENERGY_STEP_WH = 1000;

  struct Output {
    bool cosphi_valid{false};
    float cosphi{0.0f};
    bool p_cosphi_valid{false};
    float p_cosphi{0.0f};  // W
    bool p_edge_valid{false};
    float p_edge{0.0f};  // W
    bool p_fusion_valid{false};
    float p_fusion{0.0f};  // W, negative while SINSTS == 0
    // Diagnostics
    bool restarted{false};       // the accumulation was restarted by this frame (lost frames, glitch)
    uint32_t period_ms{0};       // time since the previous frame
    int64_t energy_step_wh{0};   // index change since the previous frame
  };

  PowerEstimator() { this->reset_(); }

  // min_wh: active energy (Wh) that must be counted before a cos(phi) sample is taken.
  // Larger = less noise but slower to follow a change of load.
  void configure(float default_cosphi, uint8_t samples, uint8_t min_wh = 4) {
    this->min_wh_ = std::min<uint8_t>(20, std::max<uint8_t>(1, min_wh));
    this->default_cosphi_ = std::min(1.0f, std::max(0.05f, default_cosphi));
    this->samples_ = std::min<uint8_t>(MAX_SAMPLES, std::max<uint8_t>(2, samples));
    this->reset_();
  }

  // Fusion estimator parameters. tau_s: time constant of the apparent power low-pass filter;
  // max_gain: upper bound of the S variation to P variation gain (>= 1); injection_w: value
  // output (as a negative power) while the meter reports 0 VA; min_w: floor of the edge level.
  void configure_fusion(float tau_s, float max_gain, float injection_w, float min_w) {
    this->fusion_tau_s_ = std::max(1.0f, tau_s);
    this->fusion_max_gain_ = std::max(1.0f, max_gain);
    this->fusion_injection_w_ = std::max(0.0f, injection_w);
    this->fusion_min_w_ = std::max(1.0f, min_w);
  }

  // Subscribed apparent power in VA. Used to split the load range in pages.
  void set_subscribed_power(uint32_t va) {
    if (va > 0)
      this->subscribed_va_ = va;
  }
  uint32_t get_subscribed_power() const { return this->subscribed_va_; }

  // To be called once per complete TIC frame.
  //   now_ms      : monotonic time at the end of the frame
  //   apparent_va : instantaneous apparent power (SINSTS / PAPP)
  //   energy_wh   : total active energy index (EAST, or the sum of the HC/HP indexes)
  const Output &on_frame(uint32_t now_ms, uint32_t apparent_va, uint64_t energy_wh) {
    this->out_ = Output{};

    if (!this->have_prev_) {
      this->have_prev_ = true;
      this->prev_ms_ = now_ms;
      this->prev_energy_ = energy_wh;
      return this->out_;
    }

    uint32_t period = now_ms - this->prev_ms_;
    int64_t de = static_cast<int64_t>(energy_wh) - static_cast<int64_t>(this->prev_energy_);
    this->prev_ms_ = now_ms;
    this->prev_energy_ = energy_wh;
    this->out_.period_ms = period;
    this->out_.energy_step_wh = de;

    if (period == 0 || period > MAX_FRAME_PERIOD_MS || de < 0 || de > MAX_ENERGY_STEP_WH) {
      // Lost frames, meter reset or glitch: drop everything that depends on a continuous history
      this->out_.restarted = true;
      this->d_vah_ = 0.0f;
      this->d_wh_ = 0.0f;
      this->have_inc_ = false;
      this->n_ev_ = 0;
      this->ev_head_ = 0;
      this->last_dt_ms_ = 0;
      this->n_period_ = 0;
      this->period_idx_ = 0;
      this->slp_valid_ = false;
      return this->out_;
    }

    // Smoothed frame period: more stable than the raw loop-jitter-affected value. Only regular
    // frames feed the average; after lost frames the real elapsed time is used.
    float duration_ms = static_cast<float>(period);
    if (period <= NORMAL_FRAME_PERIOD_MS) {
      this->periods_[this->period_idx_] = period;
      this->period_idx_ = (this->period_idx_ + 1) % PERIOD_HISTORY;
      if (this->n_period_ < PERIOD_HISTORY)
        this->n_period_++;
      uint32_t sum = 0;
      for (uint8_t i = 0; i < this->n_period_; i++)
        sum += this->periods_[i];
      duration_ms = static_cast<float>(sum) / this->n_period_;
    }

    this->update_cosphi_(duration_ms, apparent_va, static_cast<uint32_t>(de));
    this->update_edge_(now_ms, energy_wh, static_cast<uint32_t>(de));

    this->out_.cosphi_valid = true;
    this->out_.cosphi = this->cosphi_;
    this->out_.p_cosphi_valid = true;
    this->out_.p_cosphi = static_cast<float>(apparent_va) * this->cosphi_;
    if (this->last_dt_ms_ > 0) {
      uint32_t since = now_ms - this->t_inc_ms_;
      uint32_t dt = std::max(this->last_dt_ms_, since);
      this->out_.p_edge_valid = true;
      float pe = 3600000.0f * static_cast<float>(this->last_k_) / static_cast<float>(dt);
      // Active power can never exceed the apparent power: removes the residual quantisation noise
      this->out_.p_edge = std::min(pe, static_cast<float>(apparent_va));
    }
    this->update_fusion_(duration_ms, apparent_va);
    return this->out_;
  }

  float get_cosphi() const { return this->cosphi_; }

 protected:
  void reset_() {
    this->have_prev_ = false;
    this->have_inc_ = false;
    this->n_ev_ = 0;
    this->ev_head_ = 0;
    this->last_dt_ms_ = 0;
    this->n_period_ = 0;
    this->period_idx_ = 0;
    this->d_vah_ = 0.0f;
    this->d_wh_ = 0.0f;
    this->cosphi_ = this->default_cosphi_;
    this->page_ = 0;
    this->index_ = 0;
    this->updates_ = 0;
    for (auto &p : this->page_value_)
      p = this->default_cosphi_;
    for (auto &v : this->samples_buf_)
      v = -1.0f;  // invalid
  }

  // ---- cos(phi) estimator -------------------------------------------------------------
  void update_cosphi_(float duration_ms, uint32_t apparent_va, uint32_t de_wh) {
    // Apparent energy since the last Wh increment, in VAh
    this->d_vah_ += static_cast<float>(apparent_va) * duration_ms / 3600000.0f;
    this->d_wh_ += static_cast<float>(de_wh);

    if (this->d_vah_ <= 0.0f)
      return;

    if (this->d_wh_ >= static_cast<float>(this->min_wh_)) {
      // Enough active energy counted: direct measurement of the mean cos(phi) over the window.
      // The sample is NOT clamped to 1 here: the 1 Wh quantisation makes a single ratio noisy
      // and clamping each sample would bias a resistive load low. The mean is clamped instead.
      this->push_cosphi_(std::min(1.5f, this->d_wh_ / this->d_vah_), apparent_va);
      this->d_vah_ = 0.0f;
      this->d_wh_ = 0.0f;
    } else {
      // Window still open: the true active energy is below d_wh + 1 Wh (index is truncated),
      // so cos(phi) cannot be higher than that over d_vah. Only used to pull the estimate
      // down (typically when the load drops), never up.
      float upper = (this->d_wh_ + 1.0f) / this->d_vah_;
      if (upper <= this->cosphi_)
        this->push_cosphi_(upper, apparent_va);
    }
  }

  void push_cosphi_(float cosphi, uint32_t apparent_va) {
    // The very first sample is dropped: the accumulation window was not aligned on an increment
    if (++this->updates_ == 1)
      return;
    if (cosphi < 0.05f)
      cosphi = 0.0f;

    // The load range is split in PAGES slices of the subscribed power. A change of slice
    // means a load step: the history is replaced by the last value known for the new slice.
    const int32_t page_size = static_cast<int32_t>(this->subscribed_va_ / PAGES);
    int32_t low = page_size * this->page_ - 50;
    int32_t high = low + page_size + 50;
    int32_t va = static_cast<int32_t>(apparent_va);
    uint8_t page = this->page_;
    if (va < low || va > high)
      page = static_cast<uint8_t>(std::min<int32_t>(PAGES - 1, std::max<int32_t>(0, va * PAGES / static_cast<int32_t>(this->subscribed_va_))));

    if (page != this->page_) {
      this->index_ = this->samples_ / 2;
      for (uint8_t i = 0; i < this->samples_; i++)
        this->samples_buf_[i] = (i < this->index_) ? this->page_value_[page] : -1.0f;
    } else {
      if (this->index_ >= this->samples_)
        this->index_ = 0;
      this->samples_buf_[this->index_++] = cosphi;
    }

    float acc = 0.0f;
    uint8_t n = 0;
    for (uint8_t i = 0; i < this->samples_; i++) {
      if (this->samples_buf_[i] >= 0.0f) {
        acc += this->samples_buf_[i];
        n++;
      }
    }
    if (n > 0)
      this->cosphi_ = std::min(1.0f, acc / n);
    this->page_ = page;
    this->page_value_[page] = this->cosphi_;
  }

  // ---- fusion estimator ----------------------------------------------------------------
  void update_fusion_(float duration_ms, uint32_t apparent_va) {
    if (apparent_va == 0) {
      // Consumer meter: 0 VA means the installation is injecting (or idle). The magnitude of
      // the injection is unknown, a fixed value is reported to give the sign to the regulator.
      this->slp_valid_ = false;
      this->out_.p_fusion_valid = true;
      this->out_.p_fusion = -this->fusion_injection_w_;
      return;
    }
    const float s = static_cast<float>(apparent_va);
    if (!this->slp_valid_) {
      this->slp_ = s;
      this->slp_valid_ = true;
    } else {
      const float a = std::exp(-duration_ms / 1000.0f / this->fusion_tau_s_);
      this->slp_ = a * this->slp_ + (1.0f - a) * s;
    }
    // Level: the edge estimate when it is available, otherwise S x cos(phi) so that the output is
    // never left on a stale value (e.g. the negative one) while the edge estimator is warming up.
    const float level = this->out_.p_edge_valid ? this->out_.p_edge : this->out_.p_cosphi;
    const float pe = std::max(level, this->fusion_min_w_);
    // S/P ratio observed on the slow level, bounded: the fast variation of S is scaled by it
    const float g = std::min(std::max(this->slp_ / pe, 1.0f), this->fusion_max_gain_);
    this->out_.p_fusion_valid = true;
    this->out_.p_fusion = pe + g * (s - this->slp_);
  }

  // ---- edge estimator ------------------------------------------------------------------
  // Energy is measured between two "edges" (frames where the Wh index moved). The window is
  // stretched back over several edges until it spans EDGE_MIN_WINDOW_MS: at high power the
  // index jumps by 2-3 Wh per frame and a single step would give a very noisy ratio.
  void update_edge_(uint32_t now_ms, uint64_t energy_wh, uint32_t de_wh) {
    if (de_wh == 0)
      return;
    // reference edge: the most recent one at least EDGE_MIN_WINDOW_MS old, else the oldest known
    if (this->n_ev_ > 0) {
      int ref = -1;
      for (uint8_t i = 0; i < this->n_ev_; i++) {
        uint8_t idx = (this->ev_head_ + EDGE_EVENTS - 1 - i) % EDGE_EVENTS;  // newest first
        ref = idx;
        if (now_ms - this->ev_t_[idx] >= EDGE_MIN_WINDOW_MS)
          break;
      }
      this->last_dt_ms_ = now_ms - this->ev_t_[ref];
      this->last_k_ = static_cast<uint32_t>(energy_wh - this->ev_e_[ref]);
    }
    this->ev_t_[this->ev_head_] = now_ms;
    this->ev_e_[this->ev_head_] = energy_wh;
    this->ev_head_ = (this->ev_head_ + 1) % EDGE_EVENTS;
    if (this->n_ev_ < EDGE_EVENTS)
      this->n_ev_++;
    this->t_inc_ms_ = now_ms;
    this->have_inc_ = true;
  }

  float default_cosphi_{0.85f};
  uint8_t samples_{MAX_SAMPLES};
  uint8_t min_wh_{4};
  uint32_t subscribed_va_{6000};

  // frame bookkeeping
  bool have_prev_{false};
  uint32_t prev_ms_{0};
  uint64_t prev_energy_{0};
  uint32_t periods_[PERIOD_HISTORY]{};
  uint8_t period_idx_{0};
  uint8_t n_period_{0};

  // cos(phi) state
  float d_vah_{0.0f};
  float d_wh_{0.0f};
  float cosphi_{0.85f};
  uint8_t page_{0};
  uint8_t index_{0};
  uint32_t updates_{0};
  float page_value_[PAGES]{};
  float samples_buf_[MAX_SAMPLES]{};

  // edge state
  bool have_inc_{false};
  uint32_t t_inc_ms_{0};
  uint32_t ev_t_[EDGE_EVENTS]{};
  uint64_t ev_e_[EDGE_EVENTS]{};
  uint8_t ev_head_{0};
  uint8_t n_ev_{0};
  uint32_t last_dt_ms_{0};
  uint32_t last_k_{0};

  // fusion state
  float fusion_tau_s_{20.0f};
  float fusion_max_gain_{3.0f};
  float fusion_injection_w_{60.0f};
  float fusion_min_w_{15.0f};
  bool slp_valid_{false};
  float slp_{0.0f};

  Output out_{};
};

}  // namespace esphome::teleinfo
