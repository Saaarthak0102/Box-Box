#ifndef BOXBOX_SERVER_SERVER_HPP
#define BOXBOX_SERVER_SERVER_HPP

#include <atomic>
#include <string>

#include "ApiHandler.hpp"

namespace boxbox {

struct ServerOptions {
    int port = 8080;                 ///< 0 asks the system for a free port
    std::string root = "frontend";   ///< the folder static files are served from
    int requestTimeoutMs = 5000;     ///< the whole request head must arrive within this
    bool logRequests = true;
};

/// A small blocking HTTP server on the loopback interface, for the frontend.
///
/// It is the only code in the project that touches the network, and it lives in the separate
/// `make serve` target: the core, the CLI and the tests do not link it. It uses the operating
/// system's socket API directly (Winsock on Windows, POSIX elsewhere) and no library.
///
/// Deliberately simple and conservative:
///   * binds 127.0.0.1 only, so nothing off this machine can connect;
///   * one connection at a time. A race is a full computation and the backend answers one at a
///     time, so a second request waits its turn rather than running in parallel;
///   * the request head must arrive within requestTimeoutMs in total and is capped at
///     kMaxRequestHead bytes; no request body is ever read;
///   * every response is `Connection: close`.
class Server {
public:
    explicit Server(ServerOptions options);
    ~Server();

    Server(const Server&) = delete;
    Server& operator=(const Server&) = delete;

    /// Bind and listen. Returns false, with the reason in `error`, if the port is taken or the
    /// socket layer cannot start.
    bool start(std::string& error);

    /// The port actually bound (useful with port 0). Valid after start().
    int port() const noexcept { return port_; }

    /// Accept and answer connections until stop() is called.
    void serveForever();

    /// Ask serveForever() to return. Safe to call from another thread.
    void stop();

private:
    void handleConnection(long long connection);
    void closeListener();

    ServerOptions options_;
    ApiHandler handler_;
    long long listener_ = -1;        ///< a socket handle, widened so the header needs no platform includes
    int port_ = 0;
    bool socketsStarted_ = false;
    std::atomic<bool> stopping_{false};
};

}  // namespace boxbox

#endif  // BOXBOX_SERVER_SERVER_HPP
