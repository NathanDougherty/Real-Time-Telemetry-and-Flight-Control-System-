#include "FlightController.hpp"
#include <cmath>

FlightController::FlightController(AbortCallback cb)
    : on_abort_(std::move(cb)) {}

void FlightController::requestLaunch() {
    if (current_ == FlightState::IDLE) {
        launch_req_ = true;
    }
}

void FlightController::triggerAbort(const std::string& reason) {
    if (!aborted_) {
        aborted_  = true;
        current_  = FlightState::ABORT;
        if (on_abort_) on_abort_(reason);
    }
}

FlightState FlightController::update(const SimState& sim) {
    if (aborted_) return FlightState::ABORT;

    double dt = sim.mission_time_s - prev_time_;
    prev_time_ = sim.mission_time_s;
    state_time_ += dt;

    current_ = transition(sim, dt);
    return current_;
}

FlightState FlightController::transition(const SimState& sim, double /*dt*/) {
    switch (current_) {
        case FlightState::IDLE:
            if (launch_req_) {
                launch_req_ = false;
                state_time_ = 0.0;
                return FlightState::IGNITION;
            }
            return FlightState::IDLE;

        case FlightState::IGNITION:
            // Move to ASCENT after ignition buildup and positive velocity
            if (state_time_ > 1.2 && sim.velocity_ms > 5.0) {
                state_time_ = 0.0;
                return FlightState::ASCENT;
            }
            return FlightState::IGNITION;

        case FlightState::ASCENT:
            // Only descend at apogee (velocity crosses zero). When fuel is gone
            // but v > 0, the sim coasts naturally with no thrust — let physics
            // decelerate the rocket until it reverses.
            if (sim.velocity_ms < 0.0) {
                state_time_ = 0.0;
                return FlightState::DESCENT;
            }
            return FlightState::ASCENT;

        case FlightState::DESCENT:
            // Near ground → landing
            if (sim.altitude_m < 80.0 && sim.velocity_ms < 0.0) {
                state_time_ = 0.0;
                return FlightState::LANDING;
            }
            return FlightState::DESCENT;

        case FlightState::LANDING:
            // Touched down
            if (sim.altitude_m <= 0.1 && std::abs(sim.velocity_ms) < 0.5) {
                return FlightState::LANDING;  // hold at landed
            }
            return FlightState::LANDING;

        case FlightState::ABORT:
            return FlightState::ABORT;
    }
    return current_;
}
