#ifndef BOXBOX_SERVER_SERVER_HPP
#define BOXBOX_SERVER_SERVER_HPP

#include <atomic>
#include <mutex>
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
///   * one thread per connection, because a streamed race (GET /api/stream) holds its connection
///     for laps x pace. At most kMaxConnections connections and kMaxStreams streams at a time;
///     more get 503. The handler holds no shared state, so threads share nothing but the log line
///     and two counters;
///   * a stream stops as soon as the client goes away, or the server is stopped;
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

    static constexpr int kMaxConnections = 16;
    static constexpr int kMaxStreams = 4;

private:
    void handleConnection(long long connection);
    void closeListener();
    void log(const std::string& line);

    ServerOptions options_;
    ApiHandler handler_;
    long long listener_ = -1;        ///< a socket handle, widened so the header needs no platform includes
    int port_ = 0;
    bool socketsStarted_ = false;
    std::atomic<bool> stopping_{false};
    std::atomic<int> connections_{0};  ///< connection threads running
    std::atomic<int> streams_{0};      ///< of those, streams
    std::mutex logMutex_;
};

}  // namespace boxbox

#endif  // BOXBOX_SERVER_SERVER_HPP
