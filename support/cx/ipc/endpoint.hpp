// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cx/core/buffer.hpp>
#include <cx/core/result.hpp>
#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <stop_token>

namespace cx::ipc {

enum class ErrorCode {
    invalid_endpoint, unsupported, not_found, already_exists, permission,
    closed, would_block, timeout, interrupted, limit, invalid_frame, system
};
struct Error {
    ErrorCode code;
    std::string operation;
    std::string message;
    int native_code = 0;
};
template<class T> using Result = ::cx::Result<T, Error>;

enum class EndpointKind { unix_socket, named_pipe };

// Linux AF_UNIX supports an independent write-half shutdown. Windows named
// pipes report unsupported while leaving the owned stream open.
constexpr bool supports_write_shutdown() noexcept {
#if defined(__linux__)
    return true;
#else
    return false;
#endif
}
struct Endpoint {
    EndpointKind kind;
    // Unix: absolute filesystem socket path. Windows: logical single-component name.
    std::string address;
    static Result<Endpoint> unix_socket(std::string_view path);
    static Result<Endpoint> named_pipe(std::string_view name);
};

struct Peer {
    std::optional<std::uint64_t> process_id, user_id, group_id;
    std::string principal;
};
struct ConnectOptions {
    std::chrono::milliseconds timeout{30000};
    bool same_user = true;
};
struct ListenOptions {
    std::size_t backlog = 16;
    bool same_user = true;
};

// One owning local byte stream. A zero successful read count denotes EOF.
// All operations on an instance are confined to one owning thread.
class Connection {
    struct Impl;
    std::unique_ptr<Impl> impl_;
    explicit Connection(std::unique_ptr<Impl> impl);
    friend class Listener;
public:
    Connection();
    ~Connection();
    Connection(Connection&&) noexcept;
    Connection& operator=(Connection&&) noexcept;
    Connection(const Connection&) = delete;
    Connection& operator=(const Connection&) = delete;
    static Result<Connection> connect(const Endpoint&, ConnectOptions = {});
    Result<std::size_t> read_some(::cx::MutableBytes);
    Result<std::size_t> write_some(::cx::Bytes);
    Result<void> shutdown_write() noexcept;
    Result<std::size_t> read_some_for(::cx::MutableBytes, std::chrono::milliseconds, std::stop_token = {});
    Result<std::size_t> write_some_for(::cx::Bytes, std::chrono::milliseconds, std::stop_token = {});
    Result<Peer> peer() const;
    bool open() const noexcept;
    void close() noexcept;
};

// Owns a named endpoint and removes only resources created by this listener.
class Listener {
    struct Impl;
    std::unique_ptr<Impl> impl_;
    explicit Listener(std::unique_ptr<Impl> impl);
public:
    Listener();
    ~Listener();
    Listener(Listener&&) noexcept;
    Listener& operator=(Listener&&) noexcept;
    Listener(const Listener&) = delete;
    Listener& operator=(const Listener&) = delete;
    static Result<Listener> listen(const Endpoint&, ListenOptions = {});
    Result<Connection> accept();
    Result<Connection> accept_for(std::chrono::milliseconds, std::stop_token = {});
    bool open() const noexcept;
    void close() noexcept;
};

} // namespace cx::ipc

