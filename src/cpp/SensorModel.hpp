#pragma once
#include <random>

struct SensorReadings {
    double baro_altitude_m   = 0.0;  // barometer
    double imu_accel_ms2     = 0.0;  // IMU vertical acceleration
    double imu_velocity_ms   = 0.0;  // IMU integrated velocity
    double fuel_pressure_bar = 0.0;  // propellant feed pressure proxy
};

class SensorModel {
public:
    SensorModel();

    SensorReadings sample(double true_altitude, double true_accel,
                          double true_velocity, double fuel_kg);

private:
    std::mt19937                       rng_;
    std::normal_distribution<double>   baro_noise_{0.0, 1.8};
    std::normal_distribution<double>   imu_accel_noise_{0.0, 0.5};
    std::normal_distribution<double>   imu_vel_noise_{0.0, 0.3};
    std::normal_distribution<double>   pressure_noise_{0.0, 0.12};
};
