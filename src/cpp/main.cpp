#include "FlightSimulator.hpp"
#include "FlightController.hpp"
#include "SensorModel.hpp"
#include "FaultDetector.hpp"
#include "TelemetryServer.hpp"
#include "DataLogger.hpp"

#include <iostream>
#include <sstream>
#include <iomanip>
#include <chrono>
#include <thread>
#include <atomic>
#include <csignal>
#include <cstring>

static constexpr int    PORT              = 9000;
static constexpr double TICK_HZ           = 50.0;
static constexpr double TICK_S            = 1.0 / TICK_HZ;
static constexpr int    IGNITION_DELAY_S  = 3;

static std::atomic<bool> g_running{true};

static void sighandler(int) { g_running = false; }

static std::string buildPacket(const SimState& sim,
                                const SensorReadings& sensors,
                                bool fault, const std::string& reason,
                                int clients) {
    std::ostringstream js;
    js << std::fixed << std::setprecision(3);

    auto now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();

    js << "{"
       << "\"ts_ms\":"         << now_ms                        << ","
       << "\"mission_time\":"  << sim.mission_time_s            << ","
       << "\"state\":\""       << stateToString(sim.state)      << "\","
       << "\"altitude\":"      << sim.altitude_m                << ","
       << "\"velocity\":"      << sim.velocity_ms               << ","
       << "\"acceleration\":"  << sim.acceleration_ms2          << ","
       << "\"fuel_kg\":"       << sim.fuel_kg                   << ","
       << "\"thrust_n\":"      << sim.thrust_n                  << ","
       << "\"mass_kg\":"       << sim.mass_kg                   << ","
       << "\"baro_alt\":"      << sensors.baro_altitude_m       << ","
       << "\"imu_accel\":"     << sensors.imu_accel_ms2         << ","
       << "\"imu_vel\":"       << sensors.imu_velocity_ms       << ","
       << "\"fuel_pressure\":"  << sensors.fuel_pressure_bar    << ","
       << "\"fault\":"         << (fault ? "true" : "false")    << ","
       << "\"fault_reason\":\"" << reason                       << "\","
       << "\"clients\":"       << clients
       << "}\n";

    return js.str();
}

int main(int argc, char* argv[]) {
    std::signal(SIGINT,  sighandler);
    std::signal(SIGTERM, sighandler);

    bool   inject_fault = false;
    double speedup      = 5.0;   // default 5× faster than real-time
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--fault") == 0) inject_fault = true;
        if (std::strcmp(argv[i], "--realtime") == 0) speedup = 1.0;
        if (std::strcmp(argv[i], "--speedup") == 0 && i + 1 < argc)
            speedup = std::atof(argv[++i]);
    }
    // Wall-clock microseconds between ticks
    int tick_us = static_cast<int>((TICK_S / speedup) * 1e6);
    std::cout << "[Main] Speedup: " << speedup << "x  (--realtime or --speedup N to change)\n";

    // --- components ---
    TelemetryServer server(PORT);
    FlightSimulator sim;
    FaultDetector   faults;
    SensorModel     sensors;

    bool           abort_fired = false;
    std::string    abort_reason;
    FlightController controller([&](const std::string& r) {
        abort_fired  = true;
        abort_reason = r;
        std::cerr << "[ABORT] " << r << "\n";
    });

    auto log_path = std::string("logs/flight_") +
                    std::to_string(std::chrono::system_clock::now()
                                       .time_since_epoch().count()) + ".ndjson";
    DataLogger logger(log_path);

    server.start();

    std::cout << "[Main] Simulation starting. Launch in "
              << IGNITION_DELAY_S << "s...\n";

    auto next_tick = std::chrono::steady_clock::now();
    double countdown = IGNITION_DELAY_S;
    bool   launched  = false;

    // Optional fault injection timer (--fault flag: inject at T+15s)
    double fault_inject_time = inject_fault ? 15.0 : 1e9;

    while (g_running) {
        auto tick_start = std::chrono::steady_clock::now();

        // Accept any newly connected clients (non-blocking)
        server.poll();

        // Countdown to launch
        if (!launched && countdown > 0.0) {
            countdown -= TICK_S;
        } else if (!launched) {
            controller.requestLaunch();
            launched = true;
        }

        FlightState fs = controller.update(sim.getState());
        sim.step(TICK_S, fs);

        auto& s = sim.getState();
        SensorReadings sr = sensors.sample(s.altitude_m, s.acceleration_ms2,
                                           s.velocity_ms, s.fuel_kg);

        // Inject artificial fault for demo
        if (inject_fault && s.mission_time_s >= fault_inject_time) {
            sr.imu_accel_ms2 = 90.0;   // ~9.2g → exceeds 8g limit → fault fires
            fault_inject_time = 1e9;
        }

        auto fr = faults.check(s, sr);
        if (fr.fault_detected && !abort_fired)
            controller.triggerAbort(fr.reason);

        std::string pkt = buildPacket(s, sr, fr.fault_detected, fr.reason,
                                      server.clientCount());
        server.broadcast(pkt);
        logger.log(s, sr, fr.fault_detected, fr.reason);

        // Print to stdout at 5 Hz
        static int print_ctr = 0;
        if (++print_ctr % 10 == 0) {
            std::cout << "[T+" << std::fixed << std::setprecision(1)
                      << s.mission_time_s << "s] "
                      << stateToString(s.state)
                      << "  alt=" << std::setprecision(1) << s.altitude_m << "m"
                      << "  vel=" << s.velocity_ms << "m/s"
                      << "  fuel=" << std::setprecision(1) << s.fuel_kg << "kg\n";
        }

        // Mission complete
        if (s.state == FlightState::LANDING && s.altitude_m <= 0.1
                && s.mission_time_s > 5.0) {
            std::cout << "[Main] Landing complete. Mission time: "
                      << s.mission_time_s << "s. Log: " << log_path << "\n";
            std::this_thread::sleep_for(std::chrono::seconds(2));
            break;
        }
        if (s.state == FlightState::ABORT && s.mission_time_s > 2.0) {
            std::cout << "[Main] Abort complete. Reason: " << abort_reason << "\n";
            std::this_thread::sleep_for(std::chrono::seconds(2));
            break;
        }

        // Precise tick pacing
        next_tick += std::chrono::microseconds(tick_us);
        std::this_thread::sleep_until(next_tick);
    }

    return 0;
}
