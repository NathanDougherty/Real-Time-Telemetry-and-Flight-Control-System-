#pragma once
#include <string>
#include <vector>

// Single-threaded TCP server using non-blocking accept via select().
// poll() is called by the sim loop each tick — no background thread needed.
class TelemetryServer {
public:
    explicit TelemetryServer(int port);
    ~TelemetryServer();

    void start();
    void poll();   // call once per tick to accept new clients (non-blocking)
    void broadcast(const std::string& json_line);
    int  clientCount() const { return static_cast<int>(client_fds_.size()); }

private:
    int              port_;
    int              server_fd_ = -1;
    std::vector<int> client_fds_;
};
