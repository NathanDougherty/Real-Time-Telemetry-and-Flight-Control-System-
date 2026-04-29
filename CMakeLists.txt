cmake_minimum_required(VERSION 3.16)
project(FlightTelemetry CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(CMAKE_CXX_FLAGS_RELEASE "-O3 -DNDEBUG")
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

set(SOURCES
    src/cpp/main.cpp
    src/cpp/FlightSimulator.cpp
    src/cpp/FlightController.cpp
    src/cpp/SensorModel.cpp
    src/cpp/FaultDetector.cpp
    src/cpp/TelemetryServer.cpp
    src/cpp/DataLogger.cpp
)

add_executable(telemetry_server ${SOURCES})
target_include_directories(telemetry_server PRIVATE src/cpp)

# No extra thread library needed — single-threaded server uses non-blocking select()

# Build artifact goes to project root for easy access
set_target_properties(telemetry_server PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_SOURCE_DIR}/build
)
