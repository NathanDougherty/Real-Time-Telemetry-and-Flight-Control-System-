# Real-Time Telemetry and Flight Control System

A simulated rocket avionics stack — C++ telemetry server streaming live sensor data over TCP, with a Python ground station dashboard and flight log replay engine.

```
┌─────────────────────────────┐        TCP :9000       ┌────────────────────────────┐
│   C++ Telemetry Server      │ ─── NDJSON packets ──► │   Python Ground Station    │
│                             │        sub-10ms         │                            │
│  FlightSimulator (physics)  │                         │  Rich live dashboard       │
│  FlightController (FSM)     │                         │  Latency monitor           │
│  SensorModel (IMU + baro)   │                         │  State transition log      │
│  FaultDetector (abort)      │                         │  Fault alerts              │
│  DataLogger (.ndjson log)   │                         │                            │
│  TelemetryServer (TCP)      │                         │  replay_engine.py          │
└─────────────────────────────┘                         └────────────────────────────┘
```

## Features

- **Low-latency telemetry pipeline** — C++ server broadcasts at 50 Hz over TCP with `TCP_NODELAY`. Loopback latency < 1 ms.
- **Finite-state flight controller** — `IDLE → IGNITION → ASCENT → DESCENT → LANDING` with automatic abort (`ABORT`) on fault detection.
- **Multithreaded** — dedicated accept thread handles multiple simultaneous clients; sim loop and I/O never block each other.
- **Noisy sensor model** — Gaussian noise on IMU (accelerometer + velocity) and barometer; fuel pressure sensor with proportional noise.
- **Fault detection & abort** — monitors g-load, barometer/IMU divergence, fuel pressure, and descent rate. Automatic abort with reason string.
- **NDJSON logging** — every packet written to `logs/flight_<timestamp>.ndjson` for post-mission analysis.
- **Replay engine** — re-streams any log file at configurable speed, with optional TCP broadcast for replaying into the live dashboard.

## Build

```bash
# Requires: cmake ≥ 3.16, clang++/g++ (C++17), Python 3 + pip

cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel

pip install rich
```

## Run

```bash
# Terminal 1 — server + dashboard (5× speedup, ~40s real time for full mission)
./run.sh

# With fault injection (abort fires ~T+15s)
./run.sh --fault

# Real-time speed
./run.sh --realtime

# Custom speedup
./run.sh --speedup 10
```

Or manually:
```bash
# Terminal 1
./build/telemetry_server [--speedup N] [--fault] [--realtime]

# Terminal 2
python3 src/python/ground_station.py [--host 127.0.0.1] [--port 9000]
```

## Replay

```bash
# Summary only
python3 src/python/replay_engine.py logs/flight_<ts>.ndjson --list

# Replay to stdout at 2× speed
python3 src/python/replay_engine.py logs/flight_<ts>.ndjson --speed 2.0

# Replay + re-broadcast on port 9001 (connect ground station with --port 9001)
python3 src/python/replay_engine.py logs/flight_<ts>.ndjson --serve
```

## Architecture

### C++ Server (`src/cpp/`)

| File | Responsibility |
|------|---------------|
| `FlightSimulator` | 6-DOF physics: thrust, drag, gravity, fuel burn |
| `FlightController` | FSM — state transitions, abort handling |
| `SensorModel` | Gaussian noise on IMU + barometer readings |
| `FaultDetector` | G-load, sensor divergence, pressure, descent rate |
| `TelemetryServer` | TCP server, per-client threads, `TCP_NODELAY` |
| `DataLogger` | Thread-safe NDJSON writer |
| `main.cpp` | Sim loop at 50 Hz, speedup control, packet serialization |

### Python Client (`src/python/`)

| File | Responsibility |
|------|---------------|
| `telemetry_client.py` | TCP client, background recv thread, packet history |
| `ground_station.py` | Rich live dashboard: telemetry, sensors, sparklines, fault log |
| `replay_engine.py` | Log replay with timing, summary stats, optional TCP re-broadcast |

### Wire Format

Newline-delimited JSON (NDJSON). Example packet:
```json
{"ts_ms":1711234567890,"mission_time":12.34,"state":"ASCENT","altitude":450.1,
 "velocity":95.3,"acceleration":11.2,"fuel_kg":32.1,"thrust_n":3000.0,"mass_kg":132.1,
 "baro_alt":451.8,"imu_accel":11.7,"imu_vel":95.0,"fuel_pressure":199.4,
 "fault":false,"fault_reason":"","clients":1}
```

### Flight Profile (nominal)

| Phase | Time | Event |
|-------|------|-------|
| IDLE | T+0s | Waiting for launch command |
| IGNITION | T+3s | Engine ramps to full thrust over 1.2s |
| ASCENT | T+4.4s | Max thrust, fuel burning at 3 kg/s |
| DESCENT | T+30s | Apogee ~1870m, parachute deployed |
| LANDING | T+197s | Alt < 80m, terminal velocity ~11 m/s |
| Touchdown | T+204s | Mission complete |
