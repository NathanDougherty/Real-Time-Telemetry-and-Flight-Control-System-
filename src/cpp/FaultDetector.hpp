#pragma once
#include "FlightSimulator.hpp"
#include "SensorModel.hpp"
#include <string>
#include <functional>

struct FaultResult {
    bool        fault_detected = false;
    std::string reason;
};

class FaultDetector {
public:
    FaultResult check(const SimState& sim, const SensorReadings& sensors);

private:
    static constexpr double MAX_ACCEL_G          = 8.0;    // g-force limit
    static constexpr double SENSOR_DIVERGE_M     = 40.0;   // baro vs IMU altitude drift
    static constexpr double MIN_FUEL_PRESSURE_BAR = 15.0;  // low pressure during ascent
    static constexpr double MAX_DESCENT_RATE_MS  = -120.0; // terminal velocity exceeded

    double imu_altitude_integrated_ = 0.0;
    double prev_time_               = 0.0;

    void integrateIMUAltitude(const SimState& sim, const SensorReadings& s);
};
