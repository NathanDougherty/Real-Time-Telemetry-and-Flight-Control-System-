#pragma once
#include <chrono>

enum class FlightState {
    IDLE,
    IGNITION,
    ASCENT,
    DESCENT,
    LANDING,
    ABORT
};

const char* stateToString(FlightState s);

struct SimState {
    double altitude_m       = 0.0;
    double velocity_ms      = 0.0;
    double acceleration_ms2 = 0.0;
    double fuel_kg          = 50.0;
    double thrust_n         = 0.0;
    double drag_n           = 0.0;
    double mass_kg          = 150.0;
    FlightState state       = FlightState::IDLE;
    double mission_time_s   = 0.0;
    bool   abort_flag       = false;
    std::string abort_reason;
};

class FlightSimulator {
public:
    // Small sounding rocket: ~3 km apogee, ~90s coast+descent
    static constexpr double DRY_MASS_KG         = 100.0;
    static constexpr double FUEL_MASS_KG         = 50.0;
    static constexpr double MAX_THRUST_N         = 3000.0;
    static constexpr double BURN_RATE_KGS        = 3.0;    // 16.7s burn
    static constexpr double DRAG_COEFF           = 0.65;
    static constexpr double REF_AREA_M2          = 0.20;   // ~50 cm diameter
    static constexpr double AIR_DENSITY          = 1.225;
    static constexpr double GRAVITY              = 9.81;
    static constexpr double IGNITION_DURATION_S  = 1.2;

    FlightSimulator();

    void step(double dt_s, FlightState state);
    const SimState& getState() const { return state_; }
    SimState& getMutableState() { return state_; }

private:
    SimState state_;
    double   ignition_timer_ = 0.0;

    double computeThrust(FlightState state, double dt);
    double computeDrag() const;
};
