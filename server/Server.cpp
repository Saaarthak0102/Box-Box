#include "Server.hpp"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstddef>
#include <cstring>
#include <iostream>
#include <sstream>
#include <string>
#include <thread>
#include <utility>

#include "boxbox/JsonWriter.hpp"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#endif

namespace boxbox {

namespace {

#ifdef _WIN32
using Handle = SOCKET;
const Handle kInvalidHandle = INVALID_SOCKET;
void closeHandle(Handle h) { closesocket(h); }
std::string lastErrorText() { return "error " + std::to_string(WSAGetLastError()); }
#else
using Handle = int;
const Handle kInvalidHandle = -1;
void closeHandle(Handle h) { close(h); }
std::string lastErrorText() { return std::strerror(errno); }
#endif

Handle toHandle(long long value) { return static_cast<Handle>(value); }
long long fromHandle(Handle value) { return static_cast<long long>(value); }

void setTimeouts(Handle h, int milliseconds) {
#ifdef _WIN32
    const DWORD timeout = static_cast<DWORD>(milliseconds);
    setsockopt(h, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout), sizeof timeout);
    setsockopt(h, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&timeout), sizeof timeout);
#else
    timeval tv;
    tv.tv_sec = milliseconds / 1000;
    tv.tv_usec = (milliseconds % 1000) * 1000;
    setsockopt(h, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    setsockopt(h, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
#endif
}

/// Send every byte, or give up when the peer stops accepting.
bool sendAll(Handle h, const std::string& data) {
    std::size_t sent = 0;
    while (sent < data.size()) {
        const int chunk = static_cast<int>(std::min<std::size_t>(data.size() - sent, 1U << 20));
        const int n = static_cast<int>(send(h, data.data() + sent, chunk, 0));
        if (n <= 0) {
            return false;
        }
        sent += static_cast<std::size_t>(n);
    }
    return true;
}

/// True when the peer has closed (or reset) the connection. A client that only listens never
/// sends again, so anything readable here is the end of the stream.
bool peerClosed(Handle h) {
    fd_set readable;
    FD_ZERO(&readable);
    FD_SET(h, &readable);
    timeval none;
    none.tv_sec = 0;
    none.tv_usec = 0;
#ifdef _WIN32
    const int ready = select(0, &readable, nullptr, nullptr, &none);
#else
    const int ready = select(h + 1, &readable, nullptr, nullptr, &none);
#endif
    if (ready <= 0) {
        return ready < 0;
    }
    char byte;
    return recv(h, &byte, 1, MSG_PEEK) <= 0;
}

/// A streamed race goes out through the socket. It refuses further lines once the client has
/// gone or the server is stopping, which is what ends the race.
class SocketSink : public LineSink {
public:
    SocketSink(Handle h, const std::atomic<bool>& stopping) : handle_(h), stopping_(stopping) {}

    bool write(const std::string& line) override {
        if (gone_ || stopping_) {
            return false;
        }
        if (!sendAll(handle_, line)) {
            gone_ = true;
        }
        return !gone_;
    }

    /// Wait `ms`, in short slices, noticing a client that leaves in the meantime.
    void pause(int ms) {
        for (int waited = 0; waited < ms && !gone_ && !stopping_; waited += 50) {
            std::this_thread::sleep_for(std::chrono::milliseconds(std::min(50, ms - waited)));
            if (peerClosed(handle_)) {
                gone_ = true;
            }
        }
    }

private:
    Handle handle_;
    const std::atomic<bool>& stopping_;
    bool gone_ = false;
};

HttpResponse errorResponse(int status, const std::string& message) {
    HttpResponse response;
    response.status = status;
    std::ostringstream body;
    JsonWriter json(body);
    json.beginObject().key("error").string(message).endObject();
    response.body = body.str();
    return response;
}

}  // namespace

Server::Server(ServerOptions options) : options_(std::move(options)), handler_(options_.root) {}

void Server::log(const std::string& line) {
    const std::lock_guard<std::mutex> guard(logMutex_);
    std::cout << line << std::endl;
}

Server::~Server() {
    stopping_ = true;
    closeListener();
    // Connection threads are detached and refer to this object, so wait for them. They notice
    // stopping_ within one 50 ms slice.
    for (int waited = 0; connections_ > 0 && waited < 5000; waited += 10) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
#ifdef _WIN32
    if (socketsStarted_) {
        WSACleanup();
    }
#endif
}

void Server::closeListener() {
    if (listener_ >= 0) {
        closeHandle(toHandle(listener_));
        listener_ = -1;
    }
}

bool Server::start(std::string& error) {
#ifdef _WIN32
    WSADATA data;
    if (WSAStartup(MAKEWORD(2, 2), &data) != 0) {
        error = "the Windows socket layer could not start";
        return false;
    }
    socketsStarted_ = true;
#endif

    if (options_.port < 0 || options_.port > 65535) {
        error = "the port must be between 0 and 65535";
        return false;
    }

    const Handle listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listener == kInvalidHandle) {
        error = "could not create a socket: " + lastErrorText();
        return false;
    }

    // Windows lets SO_REUSEADDR steal a port another program is using, so it asks for exclusive
    // use instead; elsewhere SO_REUSEADDR just allows a quick restart.
#ifdef _WIN32
    const int exclusive = 1;
    setsockopt(listener, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&exclusive), sizeof exclusive);
#else
    const int reuse = 1;
    setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof reuse);
#endif

    sockaddr_in address;
    std::memset(&address, 0, sizeof address);
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);  // 127.0.0.1 and nothing else
    address.sin_port = htons(static_cast<unsigned short>(options_.port));

    if (bind(listener, reinterpret_cast<sockaddr*>(&address), sizeof address) != 0) {
        error = "could not use port " + std::to_string(options_.port) + " (is another server running?): " + lastErrorText();
        closeHandle(listener);
        return false;
    }
    if (listen(listener, 8) != 0) {
        error = "could not listen: " + lastErrorText();
        closeHandle(listener);
        return false;
    }

    sockaddr_in bound;
    socklen_t length = sizeof bound;
    if (getsockname(listener, reinterpret_cast<sockaddr*>(&bound), &length) == 0) {
        port_ = ntohs(bound.sin_port);
    } else {
        port_ = options_.port;
    }
    listener_ = fromHandle(listener);
    return true;
}

void Server::stop() {
    stopping_ = true;
    closeListener();
}

void Server::serveForever() {
    while (!stopping_) {
        const Handle connection = accept(toHandle(listener_), nullptr, nullptr);
        if (connection == kInvalidHandle) {
            if (stopping_) {
                break;
            }
            continue;  // a failed accept is not fatal; wait for the next one
        }
        if (connections_ >= kMaxConnections) {
            sendAll(connection, errorResponse(503, "the backend is busy; try again shortly").serialize());
            closeHandle(connection);
            continue;
        }
        ++connections_;
        try {
            std::thread([this, connection]() {
                try {
                    handleConnection(fromHandle(connection));
                } catch (...) {
                    // A failure on one connection must never take the server down.
                }
                closeHandle(connection);
                --connections_;
            }).detach();
        } catch (const std::exception&) {  // the system would not start a thread
            --connections_;
            closeHandle(connection);
        }
    }
}

void Server::handleConnection(long long connectionValue) {
    const Handle connection = toHandle(connectionValue);
    setTimeouts(connection, options_.requestTimeoutMs);

    const auto begin = std::chrono::steady_clock::now();
    const auto deadline = begin + std::chrono::milliseconds(options_.requestTimeoutMs);

    // Read the request head: up to the blank line, within the cap and within the deadline overall.
    std::string head;
    bool complete = false;
    char buffer[2048];
    while (head.size() <= kMaxRequestHead + 4U && std::chrono::steady_clock::now() < deadline) {
        const int n = static_cast<int>(recv(connection, buffer, sizeof buffer, 0));
        if (n <= 0) {
            break;
        }
        head.append(buffer, static_cast<std::size_t>(n));
        const std::size_t end = head.find("\r\n\r\n");
        if (end != std::string::npos) {
            head.resize(end);
            complete = true;
            break;
        }
    }

    HttpResponse response;
    std::string requestLine = "-";
    if (!complete) {
        if (head.empty()) {
            return;  // a connection that sent nothing (a probe, or a timeout): just close it
        }
        response = (head.size() > kMaxRequestHead)
                       ? errorResponse(431, "the request head is larger than " + std::to_string(kMaxRequestHead) + " bytes")
                       : errorResponse(408, "the request did not arrive in time");
    } else {
        const RequestParse parsed = parseRequestHead(head);
        if (!parsed.ok) {
            response = errorResponse(parsed.status, parsed.error);
        } else {
            requestLine = parsed.request.method + " " + parsed.request.target;
            const bool isStream = parsed.request.method == "GET" && parsed.request.path == "/api/stream";
            if (isStream && streams_ >= kMaxStreams) {
                response = errorResponse(503, "too many races are running; try again when one finishes");
            } else if (isStream) {
                // A stream keeps this connection for laps x pace. The counter is released on every path.
                ++streams_;
                SocketSink sink(connection, stopping_);
                const Sleeper pause = [&sink](int ms) { sink.pause(ms); };
                HttpResponse early;
                std::string note;
                ApiHandler::StreamOutcome outcome = ApiHandler::StreamOutcome::Rejected;
                try {
                    outcome = handler_.handleStream(parsed.request, sink, pause, early, note);
                } catch (...) {
                    --streams_;
                    throw;
                }
                --streams_;
                if (outcome == ApiHandler::StreamOutcome::Streamed) {
                    if (options_.logRequests) {
                        const auto elapsed =
                            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - begin);
                        std::string shown = requestLine.size() > 100U ? requestLine.substr(0, 100) + "..." : requestLine;
                        log("200  " + std::to_string(elapsed.count()) + " ms  " + shown + "  [stream: " + note + "]");
                    }
                    return;  // the head and every line already went out
                }
                response = early;
            } else {
                response = handler_.handle(parsed.request);
            }
        }
    }

    sendAll(connection, response.serialize());

    if (options_.logRequests) {
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - begin);
        std::string shown = requestLine.size() > 100U ? requestLine.substr(0, 100) + "..." : requestLine;
        log(std::to_string(response.status) + "  " + std::to_string(elapsed.count()) + " ms  " + shown);
    }
}

}  // namespace boxbox
