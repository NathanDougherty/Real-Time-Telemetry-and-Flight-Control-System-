#include "FlightSimulator.hpp"
#include <cmath>
#include <algorithm>

const char* stateToString(FlightState s) {
    switch (s) {
        case FlightState::IDLE:      return "IDLE";
        case FlightState::IGNITION:  return "IGNITION";
        case FlightState::ASCENT:    return "ASCENT";
        case FlightState::DESCENT:   return "DESCENT";
        case FlightState::LANDING:   return "LANDING";
        case FlightState::ABORT:     return "ABORT";
    }
    return "UNKNOWN";
}

FlightSimulator::FlightSimulator() {
    state_.fuel_kg  = FUEL_MASS_KG;
    state_.mass_kg  = DRY_MASS_KG + FUEL_MASS_KG;
}

double FlightSimulator::computeThrust(FlightState state, double dt) {
    if (state == FlightState::IGNITION) {
        ignition_timer_ += dt;
        double ramp = std::min(ignition_timer_ / IGNITION_DURATION_S, 1.0);
        return MAX_THRUST_N * ramp;
    }
    if (state == FlightState::ASCENT && state_.fuel_kg > 0.0) {
        return MAX_THRUST_N;
    }
    return 0.0;
}

double FlightSimulator::computeDrag() const {
    double v = state_.velocity_ms;
    double sign = (v >= 0.0) ? 1.0 : -1.0;
    return sign * 0.5 * AIR_DENSITY * DRAG_COEFF * REF_AREA_M2 * v * v;
}

void FlightSimulator::step(double dt_s, FlightState flight_state) {
    state_.mission_time_s += dt_s;

    double thrust = computeThrust(flight_state, dt_s);
    state_.thrust_n = thrust;

    // Burn fuel
    if (thrust > 0.0 && state_.fuel_kg > 0.0) {
        double burned = BURN_RATE_KGS * dt_s;
        state_.fuel_kg = std::max(0.0, state_.fuel_kg - burned);
        state_.mass_kg = DRY_MASS_KG + state_.fuel_kg;
    }

    double drag = computeDrag();
    state_.drag_n = drag;

    double net_force = thrust - (state_.mass_kg * GRAVITY) - drag;
    state_.acceleration_ms2 = net_force / state_.mass_kg;

    if (flight_state == FlightState::DESCENT || flight_state == FlightState::LANDING) {
        // Parachute deployed: Cd*A ≈ 13.8 m² → terminal velocity ~12 m/s at sea level.
        // Sign convention: drag opposes velocity (same sign as computeDrag).
        const double CHUTE_CDA = 13.8;
        double v    = state_.velocity_ms;
        double sign = (v >= 0.0) ? 1.0 : -1.0;
        double chute_drag = sign * 0.5 * AIR_DENSITY * CHUTE_CDA * v * v;
        double net_descent = -(state_.mass_kg * GRAVITY) - chute_drag;
        state_.acceleration_ms2 = net_descent / state_.mass_kg;
    }

    state_.velocity_ms      += state_.acceleration_ms2 * dt_s;
    state_.altitude_m       += state_.velocity_ms * dt_s;

    if (state_.altitude_m < 0.0) {
        state_.altitude_m  = 0.0;
        state_.velocity_ms = 0.0;
    }

    state_.state = flight_state;
}
