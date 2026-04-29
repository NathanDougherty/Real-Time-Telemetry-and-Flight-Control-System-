#pragma once
#include "FlightSimulator.hpp"
#include <string>
#include <functional>

class FlightController {
public:
    using AbortCallback = std::function<void(const std::string& reason)>;

    explicit FlightController(AbortCallback cb);

    FlightState update(const SimState& sim);
    FlightState getState() const { return current_; }
    void        requestLaunch();
    void        triggerAbort(const std::string& reason);

private:
    FlightState   current_     = FlightState::IDLE;
    bool          launch_req_  = false;
    bool          aborted_     = false;
    double        state_time_  = 0.0;
    double        prev_time_   = 0.0;
    AbortCallback on_abort_;

    FlightState transition(const SimState& sim, double dt);
};
