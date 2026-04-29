#include "DataLogger.hpp"
#include <sstream>
#include <iomanip>
#include <chrono>

DataLogger::DataLogger(const std::string& path) : path_(path) {
    file_.open(path, std::ios::out | std::ios::trunc);
    if (!file_.is_open()) {
        throw std::runtime_error("Cannot open log file: " + path);
    }
}

DataLogger::~DataLogger() {
    if (file_.is_open()) file_.close();
}

static std::string escapeJson(const std::string& s) {
    std::string out;
    for (char c : s) {
        if (c == '"')       out += "\\\"";
        else if (c == '\\') out += "\\\\";
        else                out += c;
    }
    return out;
}

void DataLogger::log(const SimState& sim, const SensorReadings& sensors,
                     bool fault, const std::string& fault_reason) {
    // Wall-clock timestamp in milliseconds
    auto now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();

    std::ostringstream js;
    js << std::fixed << std::setprecision(4);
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
       << "\"fault_reason\":\"" << escapeJson(fault_reason)     << "\""
       << "}\n";

    std::lock_guard<std::mutex> lk(mu_);
    file_ << js.str();
    file_.flush();
}
