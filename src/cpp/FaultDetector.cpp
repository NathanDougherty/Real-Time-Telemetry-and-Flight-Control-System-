#include "FaultDetector.hpp"
#include <cmath>
#include <sstream>

static constexpr double G = 9.81;

void FaultDetector::integrateIMUAltitude(const SimState& sim, const SensorReadings& s) {
    double dt = sim.mission_time_s - prev_time_;
    prev_time_ = sim.mission_time_s;
    imu_altitude_integrated_ += s.imu_velocity_ms * dt;
}

FaultResult FaultDetector::check(const SimState& sim, const SensorReadings& sensors) {
    integrateIMUAltitude(sim, sensors);

    // 1. Excessive g-load — only check during powered flight.
    //    Parachute deployment produces large transient decel by design.
    if (sim.state == FlightState::IGNITION || sim.state == FlightState::ASCENT) {
        double g_load = std::abs(sensors.imu_accel_ms2) / G;
        if (g_load > MAX_ACCEL_G) {
            std::ostringstream oss;
            oss << "Excessive g-load: " << g_load << "g (limit " << MAX_ACCEL_G << "g)";
            return {true, oss.str()};
        }
    }

    // 2. Barometer / IMU altitude divergence (only meaningful post-liftoff)
    if (sim.state == FlightState::ASCENT || sim.state == FlightState::DESCENT) {
        double divergence = std::abs(sensors.baro_altitude_m - imu_altitude_integrated_);
        if (divergence > SENSOR_DIVERGE_M) {
            std::ostringstream oss;
            oss << "Sensor divergence: baro=" << sensors.baro_altitude_m
                << "m imu_integrated=" << imu_altitude_integrated_
                << "m delta=" << divergence << "m";
            return {true, oss.str()};
        }
    }

    // 3. Low fuel pressure during powered ascent
    if (sim.state == FlightState::ASCENT && sim.fuel_kg > 5.0) {
        if (sensors.fuel_pressure_bar < MIN_FUEL_PRESSURE_BAR) {
            std::ostringstream oss;
            oss << "Low fuel pressure: " << sensors.fuel_pressure_bar
                << " bar (min " << MIN_FUEL_PRESSURE_BAR << " bar)";
            return {true, oss.str()};
        }
    }

    // 4. Uncontrolled descent rate
    if (sim.state == FlightState::DESCENT && sim.velocity_ms < MAX_DESCENT_RATE_MS) {
        std::ostringstream oss;
        oss << "Uncontrolled descent: " << sim.velocity_ms << " m/s";
        return {true, oss.str()};
    }

    return {false, ""};
}
