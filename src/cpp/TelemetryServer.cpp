#include "TelemetryServer.hpp"
#include <sys/socket.h>
#include <sys/select.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdexcept>
#include <iostream>
#include <algorithm>
#include <cstring>

static void setNonBlocking(int fd) {
    int flags = fcntl(fd, F_GETFL, 0);
    fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}

TelemetryServer::TelemetryServer(int port) : port_(port) {}

TelemetryServer::~TelemetryServer() {
    for (int fd : client_fds_) ::close(fd);
    if (server_fd_ >= 0) ::close(server_fd_);
}

void TelemetryServer::start() {
    server_fd_ = ::socket(AF_INET, SOCK_STREAM, 0);
    if (server_fd_ < 0) throw std::runtime_error("socket() failed");

    int opt = 1;
    ::setsockopt(server_fd_, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
    ::setsockopt(server_fd_, SOL_SOCKET, SO_REUSEPORT, &opt, sizeof(opt));

    sockaddr_in addr{};
    addr.sin_family      = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port        = htons(static_cast<uint16_t>(port_));

    if (::bind(server_fd_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0)
        throw std::runtime_error("bind() failed on port " + std::to_string(port_));

    if (::listen(server_fd_, 16) < 0)
        throw std::runtime_error("listen() failed");

    setNonBlocking(server_fd_);
    std::cout << "[Server] Listening on port " << port_ << "\n";
}

void TelemetryServer::poll() {
    // Non-blocking accept — drains any pending connection requests
    while (true) {
        sockaddr_in client_addr{};
        socklen_t   len = sizeof(client_addr);
        int cfd = ::accept(server_fd_,
                           reinterpret_cast<sockaddr*>(&client_addr), &len);
        if (cfd < 0) break;  // EAGAIN / EWOULDBLOCK → no more pending connections

        int flag = 1;
        ::setsockopt(cfd, IPPROTO_TCP, TCP_NODELAY, &flag, sizeof(flag));
        setNonBlocking(cfd);
        client_fds_.push_back(cfd);
        std::cout << "[Server] Client connected (total=" << client_fds_.size() << ")\n";
    }
}

void TelemetryServer::broadcast(const std::string& json_line) {
    std::vector<int> dead;
    for (int fd : client_fds_) {
        ssize_t sent = ::send(fd, json_line.c_str(), json_line.size(), MSG_NOSIGNAL);
        if (sent < 0) dead.push_back(fd);
    }
    for (int fd : dead) {
        ::close(fd);
        client_fds_.erase(std::remove(client_fds_.begin(), client_fds_.end(), fd),
                          client_fds_.end());
        std::cout << "[Server] Client disconnected\n";
    }
}
