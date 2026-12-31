#pragma once

#include "esphome/core/defines.h"
#include "esphome/core/component.h"
#include "esphome/core/preferences.h"
#include "esphome/components/i2c/i2c.h"
#ifdef USE_SELECT
#include "esphome/components/select/select.h"
#endif
#include <cmath>
#include <string>
#include <utility>
#include <vector>

namespace esphome {
namespace bno055 {

// Operation mode register values (BNO055 datasheet §3.3, table 3-5).
// is_class=True on the Python side => strongly typed enum class in C++.
// Always available (not guarded by any USE_xxx) since the hub itself always exists.
enum class OperationMode : uint8_t {
  MODE_CONFIG = 0x00,
  MODE_ACCONLY = 0x01,
  MODE_MAGONLY = 0x02,
  MODE_GYROONLY = 0x03,
  MODE_ACCMAG = 0x04,
  MODE_ACCGYRO = 0x05,
  MODE_MAGGYRO = 0x06,
  MODE_AMG = 0x07,
  MODE_IMUPLUS = 0x08,
  MODE_COMPASS = 0x09,
  MODE_M4G = 0x0A,
  MODE_NDOF_FMC_OFF = 0x0B,
  MODE_NDOF = 0x0C,
};

#ifdef USE_SENSOR
// Names must mirror the keys of SENSOR_TYPES in sensor/__init__.py (the Python
// side resolves them with getattr(BNO055SensorType, key.upper())).
enum class BNO055SensorType {
  HEADING,
  ROLL,
  PITCH,
  QUATERNION_W,
  QUATERNION_X,
  QUATERNION_Y,
  QUATERNION_Z,
  LINEAR_ACCELERATION_X,
  LINEAR_ACCELERATION_Y,
  LINEAR_ACCELERATION_Z,
  GRAVITY_X,
  GRAVITY_Y,
  GRAVITY_Z,
  ACCELERATION_X,
  ACCELERATION_Y,
  ACCELERATION_Z,
  GYROSCOPE_X,
  GYROSCOPE_Y,
  GYROSCOPE_Z,
  MAGNETIC_FIELD_X,
  MAGNETIC_FIELD_Y,
  MAGNETIC_FIELD_Z,
  TEMPERATURE,
  CALIBRATION_SYSTEM,
  CALIBRATION_GYROSCOPE,
  CALIBRATION_ACCELEROMETER,
  CALIBRATION_MAGNETOMETER,
};
class BNO055Sensor;
#endif

#ifdef USE_TEXT_SENSOR
enum class BNO055TextSensorType {
  SYSTEM_STATUS,
  SYSTEM_ERROR,
};
class BNO055TextSensor;
#endif

class BNO055Component : public PollingComponent, public i2c::I2CDevice {
 public:
  // --- Config setters (codegen) ---
  void set_operation_mode(OperationMode mode) { this->operation_mode_ = mode; }
  void set_use_external_crystal(bool use_external_crystal) { this->use_external_crystal_ = use_external_crystal; }
  void set_auto_save_calibration(bool auto_save_calibration) { this->auto_save_calibration_ = auto_save_calibration; }
  void set_restore_calibration(bool restore_calibration) { this->restore_calibration_ = restore_calibration; }
  // config/sign: raw AXIS_MAP_CONFIG (0x41) / AXIS_MAP_SIGN (0x42) register
  // values, pre-computed on the Python side from x/y/z_axis + x/y/z_sign.
  void set_axis_remap(uint8_t config, uint8_t sign) {
    this->axis_map_config_ = config;
    this->axis_map_sign_ = sign;
    this->axis_remap_set_ = true;
  }

  void setup() override;
  void update() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA; }

  // --- Manual calibration control (called by the `button` platform) ---
  // Reads the chip's current offsets and stores them in flash right now, even if the
  // calibration levels are below 3/3/3/3.
  void save_calibration_now();
  // Zeroes the chip's offset registers (factory state) and overwrites the stored offsets with
  // zeros, so the sensor recalibrates from scratch and nothing stale is restored at next boot.
  void reset_calibration();

  // --- Mounting orientation (called by the `select` platform) ---
  // index 0..7 = placements P0..P7 of the datasheet (§3.4, tables 3-4/3-5), P1 = chip default.
  // Briefly switches to CONFIG mode to write AXIS_MAP_CONFIG/SIGN, stores the choice in flash
  // and publishes it to the select. The choice is restored at boot.
  void set_mounting_orientation(uint8_t index);

  // --- Entity registration (called from each platform's to_code, only
  //     compiled when that platform is actually used somewhere in the
  //     config -- hence the USE_xxx guards) ---
#ifdef USE_SENSOR
  void register_sensor(BNO055Sensor *sensor, BNO055SensorType type);
#endif
#ifdef USE_TEXT_SENSOR
  void register_text_sensor(BNO055TextSensor *sensor, BNO055TextSensorType type);
#endif
#ifdef USE_SELECT
  void register_mounting_select(select::Select *select) { this->mounting_select_ = select; }
#endif

 protected:
#ifdef USE_SENSOR
  void publish_sensor_(BNO055SensorType type, float value);
#endif
#ifdef USE_TEXT_SENSOR
  void publish_text_sensor_(BNO055TextSensorType type, const std::string &value);
#endif

  // Switches the sensor to CONFIG mode, writes SYS_TRIGGER / OPR_MODE, etc.
  // CONFIG mode is required before touching PAGE_ID, UNIT_SEL, SYS_TRIGGER,
  // AXIS_MAP_* or the offset registers; every fusion/operation mode needs
  // >= 7ms to settle, CONFIG mode needs >= 19ms (datasheet table 3-6).
  bool write_operation_mode_(OperationMode mode);

  // Reads 3 consecutive 16-bit little-endian signed registers starting at
  // `reg` and converts them to physical units using `lsb_per_unit`.
  bool read_vector_(uint8_t reg, float *x, float *y, float *z, float lsb_per_unit);
  bool read_quaternion_();
  bool read_temperature_();
  bool read_calibration_();
  bool read_system_status_(uint8_t *status, uint8_t *error);

  // Offset registers (0x55-0x6A, 22 bytes: accel/mag/gyro XYZ + 2 radii).
  // Per datasheet §3.6.4 they can only be read back reliably / written in
  // CONFIG mode, so read_offsets_() briefly switches mode and switches back.
  bool read_offsets_(uint8_t *buf22);
  bool write_offsets_(const uint8_t *buf22);
  void maybe_save_calibration_();

#ifdef USE_SENSOR
  std::vector<std::pair<BNO055SensorType, BNO055Sensor *>> sensors_;
#endif
#ifdef USE_TEXT_SENSOR
  std::vector<std::pair<BNO055TextSensorType, BNO055TextSensor *>> text_sensors_;
#endif

  OperationMode operation_mode_{OperationMode::MODE_NDOF};
  bool use_external_crystal_{true};
  bool initialized_{false};

  bool auto_save_calibration_{true};
  bool restore_calibration_{true};
  bool calibration_saved_{false};
  ESPPreferenceObject calibration_pref_;

  bool axis_remap_set_{false};
  uint8_t axis_map_config_{0x24};  // chip power-on default: identity mapping
  uint8_t axis_map_sign_{0x00};    // chip power-on default: all positive

  // Runtime mounting orientation (select platform). Index into the P0..P7 table in bno055.cpp.
  uint8_t mounting_index_{1};
  ESPPreferenceObject mounting_pref_;
#ifdef USE_SELECT
  select::Select *mounting_select_{nullptr};
#endif

  // Latest decoded values, refreshed once per update() cycle.
  float heading_{NAN}, roll_{NAN}, pitch_{NAN};
  float quaternion_w_{NAN}, quaternion_x_{NAN}, quaternion_y_{NAN}, quaternion_z_{NAN};
  float linear_accel_x_{NAN}, linear_accel_y_{NAN}, linear_accel_z_{NAN};
  float gravity_x_{NAN}, gravity_y_{NAN}, gravity_z_{NAN};
  float accel_x_{NAN}, accel_y_{NAN}, accel_z_{NAN};
  float gyro_x_{NAN}, gyro_y_{NAN}, gyro_z_{NAN};
  float mag_x_{NAN}, mag_y_{NAN}, mag_z_{NAN};
  float temperature_{NAN};
  uint8_t calib_system_{0}, calib_gyro_{0}, calib_accel_{0}, calib_mag_{0};
  uint8_t sys_status_{0}, sys_error_{0};
};

}  // namespace bno055
}  // namespace esphome
