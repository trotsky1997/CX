// SPDX-License-Identifier: Apache-2.0
#include "endpoint.hpp"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <limits>
#include <utility>
#include <vector>

namespace cx::ipc {
namespace {
class Handle {
    HANDLE value_ = INVALID_HANDLE_VALUE;
public:
    Handle() noexcept = default;
    explicit Handle(HANDLE h) noexcept : value_(h) {}
    ~Handle() { reset(); }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    Handle(Handle&& h) noexcept : value_(std::exchange(h.value_, INVALID_HANDLE_VALUE)) {}
    Handle& operator=(Handle&& h) noexcept {
        if (this != &h) {
            reset();
            value_ = std::exchange(h.value_, INVALID_HANDLE_VALUE);
        }
        return *this;
    }
    HANDLE get() const noexcept { return value_; }
    bool valid() const noexcept { return value_ && value_ != INVALID_HANDLE_VALUE; }
    void reset() noexcept {
        if (valid()) ::CloseHandle(value_);
        value_ = INVALID_HANDLE_VALUE;
    }
};

Error native_error(const char* op, DWORD code) {
    ErrorCode kind = ErrorCode::system;
    switch (code) {
    case ERROR_FILE_NOT_FOUND:
    case ERROR_PATH_NOT_FOUND: kind = ErrorCode::not_found; break;
    case ERROR_ACCESS_DENIED: kind = ErrorCode::permission; break;
    case ERROR_PIPE_BUSY: kind = ErrorCode::would_block; break;
    case ERROR_SEM_TIMEOUT: kind = ErrorCode::timeout; break;
    case ERROR_OPERATION_ABORTED: kind = ErrorCode::interrupted; break;
    case ERROR_BROKEN_PIPE:
    case ERROR_NO_DATA:
    case ERROR_PIPE_NOT_CONNECTED: kind = ErrorCode::closed; break;
    case ERROR_ALREADY_EXISTS: kind = ErrorCode::already_exists; break;
    default: break;
    }
    return {kind, op, "Windows error " + std::to_string(code), static_cast<int>(code)};
}
Error closed_error(const char* op) {
    return {ErrorCode::closed, op, "Stream or listener is closed"};
}
using Milliseconds = std::chrono::milliseconds;
using Timeout = std::optional<Milliseconds>;
using Clock = std::chrono::steady_clock;

Result<void> check_wait(const char* op, Timeout timeout, std::stop_token stop) {
    if (timeout && *timeout < Milliseconds::zero())
        return std::unexpected(Error{ErrorCode::system, op, "Negative timeout", ERROR_INVALID_PARAMETER});
    if (stop.stop_requested())
        return std::unexpected(native_error(op, ERROR_OPERATION_ABORTED));
    return {};
}

// A submitted operation owns its OVERLAPPED and event until completion is drained.
// Register cancellation after submission so an already-requested stop is observed.
template<class Start>
Result<std::size_t> pipe_operation(HANDLE pipe, const char* op, Timeout timeout,
                                   std::stop_token stop, bool reading, bool accepting,
                                   Start start) {
    auto valid = check_wait(op, timeout, stop);
    if (!valid) return std::unexpected(valid.error());
    Handle event(::CreateEventW(nullptr, TRUE, FALSE, nullptr));
    if (!event.valid()) return std::unexpected(native_error("CreateEventW", ::GetLastError()));
    OVERLAPPED overlapped{};
    overlapped.hEvent = event.get();
    const auto began = Clock::now();
    DWORD transferred = 0;
    BOOL immediate = start(&overlapped, &transferred);
    DWORD error = immediate ? ERROR_SUCCESS : ::GetLastError();
    if (accepting && error == ERROR_PIPE_CONNECTED) return std::size_t{0};
    auto finish = [&](DWORD code) -> Result<std::size_t> {
        if (!code || transferred) return static_cast<std::size_t>(transferred);
        if (reading && (code == ERROR_BROKEN_PIPE || code == ERROR_NO_DATA ||
                        code == ERROR_PIPE_NOT_CONNECTED)) return std::size_t{0};
        return std::unexpected(native_error(op, code));
    };
    if (immediate) return finish(ERROR_SUCCESS);
    if (error != ERROR_IO_PENDING) return finish(error);

    std::stop_callback cancel(stop, [&]() noexcept {
        ::CancelIoEx(pipe, &overlapped);
    });
    DWORD wait_error = ERROR_SUCCESS;
    bool timed_out = false;
    for (;;) {
        DWORD wait_ms = INFINITE;
        if (timeout) {
            auto elapsed = std::chrono::duration_cast<Milliseconds>(Clock::now() - began);
            if (elapsed >= *timeout) wait_ms = 0;
            else {
                auto remaining = (*timeout - elapsed).count();
                wait_ms = static_cast<DWORD>(std::min<std::int64_t>(remaining, INFINITE - 1ULL));
            }
        }
        DWORD status = ::WaitForSingleObject(event.get(), wait_ms);
        if (status == WAIT_OBJECT_0) break;
        if (status == WAIT_TIMEOUT) {
            if (timeout && std::chrono::duration_cast<Milliseconds>(Clock::now() - began) < *timeout)
                continue;
            timed_out = true;
        } else {
            wait_error = status == WAIT_FAILED ? ::GetLastError() : ERROR_GEN_FAILURE;
        }
        ::CancelIoEx(pipe, &overlapped);
        break;
    }
    // Even if cancellation loses the race, collect the actual completion.
    BOOL completed = ::GetOverlappedResult(pipe, &overlapped, &transferred, TRUE);
    error = completed ? ERROR_SUCCESS : ::GetLastError();
    if (!error || transferred) return finish(error);
    if (error == ERROR_OPERATION_ABORTED) {
        if (wait_error) return std::unexpected(native_error(op, wait_error));
        if (stop.stop_requested()) return std::unexpected(native_error(op, ERROR_OPERATION_ABORTED));
        if (timed_out) return std::unexpected(native_error(op, ERROR_SEM_TIMEOUT));
    }
    return finish(error);
}

Result<std::wstring> pipe_path(const Endpoint& endpoint) {
    if (endpoint.kind != EndpointKind::named_pipe)
        return std::unexpected(Error{ErrorCode::unsupported, "endpoint", "Windows requires a named pipe"});
    auto checked = Endpoint::named_pipe(endpoint.address);
    if (!checked) return std::unexpected(checked.error());
    std::wstring path = L"\\\\.\\pipe\\cx-ipc-";
    path.append(endpoint.address.begin(), endpoint.address.end());
    return path;
}

Result<std::vector<unsigned char>> token_user(HANDLE process) {
    HANDLE raw = nullptr;
    if (!::OpenProcessToken(process, TOKEN_QUERY, &raw))
        return std::unexpected(native_error("OpenProcessToken", ::GetLastError()));
    Handle token(raw);
    DWORD size = 0;
    ::GetTokenInformation(token.get(), TokenUser, nullptr, 0, &size);
    if (!size) return std::unexpected(native_error("GetTokenInformation", ::GetLastError()));
    std::vector<unsigned char> data(size);
    if (!::GetTokenInformation(token.get(), TokenUser, data.data(), size, &size))
        return std::unexpected(native_error("GetTokenInformation", ::GetLastError()));
    return data;
}
PSID user_sid(const std::vector<unsigned char>& data) {
    return reinterpret_cast<const TOKEN_USER*>(data.data())->User.Sid;
}

Result<Handle> make_instance(const std::wstring& path, bool same_user, bool first) {
    SECURITY_DESCRIPTOR descriptor{};
    SECURITY_ATTRIBUTES attributes{sizeof(SECURITY_ATTRIBUTES), nullptr, FALSE};
    std::vector<unsigned char> token_data, acl_data;
    if (same_user) {
        auto user = token_user(::GetCurrentProcess());
        if (!user) return std::unexpected(user.error());
        token_data = std::move(*user);
        PSID sid = user_sid(token_data);
        DWORD size = sizeof(ACL) + sizeof(ACCESS_ALLOWED_ACE) - sizeof(DWORD) + ::GetLengthSid(sid);
        acl_data.resize(size);
        auto acl = reinterpret_cast<PACL>(acl_data.data());
        if (!::InitializeAcl(acl, size, ACL_REVISION) ||
            !::AddAccessAllowedAce(acl, ACL_REVISION, FILE_ALL_ACCESS, sid) ||
            !::InitializeSecurityDescriptor(&descriptor, SECURITY_DESCRIPTOR_REVISION) ||
            !::SetSecurityDescriptorDacl(&descriptor, TRUE, acl, FALSE))
            return std::unexpected(native_error("pipe security", ::GetLastError()));
        attributes.lpSecurityDescriptor = &descriptor;
    }
    DWORD access = PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | (first ? FILE_FLAG_FIRST_PIPE_INSTANCE : 0);
    HANDLE h = ::CreateNamedPipeW(path.c_str(), access,
        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
        PIPE_UNLIMITED_INSTANCES, 65536, 65536, 0, &attributes);
    if (h == INVALID_HANDLE_VALUE) {
        DWORD error = ::GetLastError();
        if (first && error == ERROR_ACCESS_DENIED)
            return std::unexpected(Error{ErrorCode::already_exists, "listen", "Pipe name is unavailable", static_cast<int>(error)});
        return std::unexpected(native_error("CreateNamedPipeW", error));
    }
    return Handle(h);
}

Result<void> check_server_user(HANDLE pipe) {
    ULONG pid = 0;
    if (!::GetNamedPipeServerProcessId(pipe, &pid))
        return std::unexpected(native_error("GetNamedPipeServerProcessId", ::GetLastError()));
    Handle process(::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid));
    if (!process.valid()) return std::unexpected(native_error("OpenProcess", ::GetLastError()));
    auto remote = token_user(process.get());
    if (!remote) return std::unexpected(remote.error());
    auto local = token_user(::GetCurrentProcess());
    if (!local) return std::unexpected(local.error());
    if (!::EqualSid(user_sid(*local), user_sid(*remote)))
        return std::unexpected(Error{ErrorCode::permission, "connect", "Server belongs to another user"});
    return {};
}

Result<std::size_t> read_pipe(HANDLE pipe, ::cx::MutableBytes destination, Timeout timeout, std::stop_token stop) {
    auto valid = check_wait("read", timeout, stop);
    if (!valid) return std::unexpected(valid.error());
    if (destination.empty()) return std::size_t{0};
    DWORD count = static_cast<DWORD>(std::min<std::size_t>(destination.size(), (std::numeric_limits<DWORD>::max)()));
    return pipe_operation(pipe, "ReadFile", timeout, stop, true, false,
        [&](OVERLAPPED* ov, DWORD* n) { return ::ReadFile(pipe, destination.data(), count, n, ov); });
}
Result<std::size_t> write_pipe(HANDLE pipe, ::cx::Bytes source, Timeout timeout, std::stop_token stop) {
    auto valid = check_wait("write", timeout, stop);
    if (!valid) return std::unexpected(valid.error());
    if (source.empty()) return std::size_t{0};
    DWORD count = static_cast<DWORD>(std::min<std::size_t>(source.size(), (std::numeric_limits<DWORD>::max)()));
    return pipe_operation(pipe, "WriteFile", timeout, stop, false, false,
        [&](OVERLAPPED* ov, DWORD* n) { return ::WriteFile(pipe, source.data(), count, n, ov); });
}
} // namespace

struct Connection::Impl {
    Handle pipe;
    bool server;
    Impl(Handle h, bool s) : pipe(std::move(h)), server(s) {}
};
Connection::Connection() = default;
Connection::Connection(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
Connection::~Connection() = default;
Connection::Connection(Connection&&) noexcept = default;
Connection& Connection::operator=(Connection&&) noexcept = default;
bool Connection::open() const noexcept { return impl_ && impl_->pipe.valid(); }
void Connection::close() noexcept { impl_.reset(); }

Result<Connection> Connection::connect(const Endpoint& endpoint, ConnectOptions options) {
    auto path = pipe_path(endpoint);
    if (!path) return std::unexpected(path.error());
    auto valid = check_wait("connect", options.timeout, {});
    if (!valid) return std::unexpected(valid.error());
    const auto start = Clock::now();
    for (;;) {
        HANDLE raw = ::CreateFileW(path->c_str(), GENERIC_READ | GENERIC_WRITE, 0,
                                   nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
        if (raw != INVALID_HANDLE_VALUE) {
            Handle pipe(raw);
            if (options.same_user) {
                auto checked = check_server_user(pipe.get());
                if (!checked) return std::unexpected(checked.error());
            }
            return Connection(std::make_unique<Impl>(std::move(pipe), false));
        }
        DWORD error = ::GetLastError();
        if (error != ERROR_PIPE_BUSY) return std::unexpected(native_error("connect", error));
        auto elapsed = std::chrono::duration_cast<Milliseconds>(Clock::now() - start);
        if (elapsed >= options.timeout)
            return std::unexpected(native_error("connect", ERROR_SEM_TIMEOUT));
        DWORD wait = static_cast<DWORD>(std::min<std::int64_t>((options.timeout - elapsed).count(), 1000));
        if (!::WaitNamedPipeW(path->c_str(), wait)) {
            error = ::GetLastError();
            if (error != ERROR_SEM_TIMEOUT && error != ERROR_PIPE_BUSY)
                return std::unexpected(native_error("WaitNamedPipeW", error));
        }
    }
}
Result<std::size_t> Connection::read_some(::cx::MutableBytes destination) {
    if (!open()) return std::unexpected(closed_error("read"));
    return read_pipe(impl_->pipe.get(), destination, std::nullopt, {});
}
Result<std::size_t> Connection::write_some(::cx::Bytes source) {
    if (!open()) return std::unexpected(closed_error("write"));
    return write_pipe(impl_->pipe.get(), source, std::nullopt, {});
}
Result<std::size_t> Connection::read_some_for(::cx::MutableBytes destination, Milliseconds timeout, std::stop_token stop) {
    if (!open()) return std::unexpected(closed_error("read"));
    return read_pipe(impl_->pipe.get(), destination, timeout, stop);
}
Result<std::size_t> Connection::write_some_for(::cx::Bytes source, Milliseconds timeout, std::stop_token stop) {
    if (!open()) return std::unexpected(closed_error("write"));
    return write_pipe(impl_->pipe.get(), source, timeout, stop);
}
Result<void> Connection::shutdown_write() noexcept {
    if (!open()) return std::unexpected(Error{ErrorCode::closed,"shutdown_write","connection is closed"});
    return std::unexpected(Error{ErrorCode::unsupported,"shutdown_write","named pipes do not support independent write-half shutdown"});
}
Result<Peer> Connection::peer() const {
    if (!open()) return std::unexpected(closed_error("peer"));
    ULONG pid = 0;
    BOOL ok = impl_->server ? ::GetNamedPipeClientProcessId(impl_->pipe.get(), &pid)
                            : ::GetNamedPipeServerProcessId(impl_->pipe.get(), &pid);
    if (!ok) return std::unexpected(native_error("peer", ::GetLastError()));
    Peer result;
    result.process_id = pid;
    return result;
}

struct Listener::Impl {
    std::wstring path;
    bool same_user;
    Handle pending;
    bool connected = false;
    Impl(std::wstring p, bool same, Handle h)
        : path(std::move(p)), same_user(same), pending(std::move(h)) {}
};
Listener::Listener() = default;
Listener::Listener(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
Listener::~Listener() = default;
Listener::Listener(Listener&&) noexcept = default;
Listener& Listener::operator=(Listener&&) noexcept = default;
bool Listener::open() const noexcept { return impl_ && impl_->pending.valid(); }
void Listener::close() noexcept { impl_.reset(); }
Result<Listener> Listener::listen(const Endpoint& endpoint, ListenOptions options) {
    auto path = pipe_path(endpoint);
    if (!path) return std::unexpected(path.error());
    auto pipe = make_instance(*path, options.same_user, true);
    if (!pipe) return std::unexpected(pipe.error());
    return Listener(std::make_unique<Impl>(std::move(*path), options.same_user, std::move(*pipe)));
}
namespace {
Result<std::size_t> accept_pipe(HANDLE pipe, Timeout timeout, std::stop_token stop) {
    auto result = pipe_operation(pipe, "ConnectNamedPipe", timeout, stop, false, true,
        [&](OVERLAPPED* ov, DWORD*) { return ::ConnectNamedPipe(pipe, ov); });
    if (!result && result.error().code == ErrorCode::closed) {
        // A client may have disconnected before the accept was issued.
        ::DisconnectNamedPipe(pipe);
    }
    return result;
}
} // namespace
Result<Connection> Listener::accept() {
    if (!open()) return std::unexpected(closed_error("accept"));
    if (!impl_->connected) {
        auto accepted = accept_pipe(impl_->pending.get(), std::nullopt, {});
        if (!accepted) return std::unexpected(accepted.error());
        impl_->connected = true;
    }
    auto next = make_instance(impl_->path, impl_->same_user, false);
    if (!next) return std::unexpected(next.error());
    auto connection = std::make_unique<Connection::Impl>(std::move(impl_->pending), true);
    impl_->pending = std::move(*next);
    impl_->connected = false;
    return Connection(std::move(connection));
}
Result<Connection> Listener::accept_for(Milliseconds timeout, std::stop_token stop) {
    if (!open()) return std::unexpected(closed_error("accept"));
    auto valid = check_wait("accept", timeout, stop);
    if (!valid) return std::unexpected(valid.error());
    if (!impl_->connected) {
        auto accepted = accept_pipe(impl_->pending.get(), timeout, stop);
        if (!accepted) return std::unexpected(accepted.error());
        impl_->connected = true;
    }
    auto next = make_instance(impl_->path, impl_->same_user, false);
    if (!next) return std::unexpected(next.error());
    auto connection = std::make_unique<Connection::Impl>(std::move(impl_->pending), true);
    impl_->pending = std::move(*next);
    impl_->connected = false;
    return Connection(std::move(connection));
}
} // namespace cx::ipc
#endif
