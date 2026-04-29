#pragma once
#include "FlightSimulator.hpp"
#include "SensorModel.hpp"
#include <fstream>
#include <string>
#include <mutex>

class DataLogger {
public:
    explicit DataLogger(const std::string& path);
    ~DataLogger();

    void log(const SimState& sim, const SensorReadings& sensors,
             bool fault, const std::string& fault_reason);

    const std::string& path() const { return path_; }

private:
    std::string   path_;
    std::ofstream file_;
    std::mutex    mu_;
};
