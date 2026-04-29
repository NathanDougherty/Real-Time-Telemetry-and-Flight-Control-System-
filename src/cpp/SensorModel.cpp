#include "SensorModel.hpp"
#include <chrono>
#include <cmath>

SensorModel::SensorModel()
    : rng_(std::chrono::steady_clock::now().time_since_epoch().count()) {}

SensorReadings SensorModel::sample(double true_altitude, double true_accel,
                                   double true_velocity, double fuel_kg) {
    SensorReadings r;
    r.baro_altitude_m   = true_altitude  + baro_noise_(rng_);
    r.imu_accel_ms2     = true_accel     + imu_accel_noise_(rng_);
    r.imu_velocity_ms   = true_velocity  + imu_vel_noise_(rng_);

    // Fuel pressure: roughly proportional to remaining fuel (0-300 bar range)
    double nominal_pressure = (fuel_kg / 50.0) * 280.0 + 20.0;
    r.fuel_pressure_bar = std::max(0.0, nominal_pressure + pressure_noise_(rng_) * 5.0);

    return r;
}
