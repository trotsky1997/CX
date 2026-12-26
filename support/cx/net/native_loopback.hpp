#pragma once
// SPDX-License-Identifier: Apache-2.0
#include <cx/core/byte_buffer.hpp>
#include <cxc/network.h>

namespace cx::net {

// Supported ordinary Native scope: same task-owned live loopback listener,
// kernel-selected port, bounded partial byte transfers. No external address,
// resolver, PATH, TLS or general Strict socket capability.
enum class SocketStatus : int {
    ok, eof, would_block, timeout, canceled,
    invalid_input, invalid_handle, native_failure, invalid_result
};
struct SocketResult {
    SocketStatus status = SocketStatus::ok;
    int native_error = 0;       // actual negative provider return
    unsigned int transferred = 0;
    unsigned int ready = 0;     // actual readiness bits
    unsigned int wait_calls = 0;
    unsigned int io_calls = 0;
    unsigned int close_calls = 0;
    int close_error = 0;
};

namespace loopback_detail {
inline SocketStatus result(SocketResult& out,SocketStatus status) noexcept {
    out.status = status;
    return status;
}
inline SocketStatus native_failure(SocketResult& out,int rc) noexcept {
    out.native_error = rc;
    if(rc == -11) return result(out,SocketStatus::would_block);
    if(rc == -110) return result(out,SocketStatus::timeout);
    if(rc == -125) return result(out,SocketStatus::canceled);
    if(rc == -9) return result(out,SocketStatus::invalid_handle);
    return result(out,SocketStatus::native_failure);
}
inline bool timeout_valid(int timeout_ms) noexcept {
    return timeout_ms >= 0 && timeout_ms <= 2000;
}
inline SocketStatus wait(int fd,unsigned int events,int timeout_ms,bool canceled,SocketResult& out) noexcept {
    if(fd < 0) return result(out,SocketStatus::invalid_handle);
    if(events == 0u || events > 3u || !timeout_valid(timeout_ms))
        return result(out,SocketStatus::invalid_input);
    unsigned int ready = 0;
    ++out.wait_calls;
    const int rc = cx_net_wait(fd,events,static_cast<unsigned int>(timeout_ms),canceled,&ready);
    if(rc < 0) return native_failure(out,rc);
    if(rc != 0 || (ready & events) != ready)
        return result(out,SocketStatus::invalid_result);
    out.ready = ready;
    if(ready == 0u)
        return result(out,timeout_ms == 0 ? SocketStatus::would_block : SocketStatus::timeout);
    return result(out,SocketStatus::ok);
}
// Linux close releases the descriptor; do not retry a failing close and
// accidentally close a subsequently reused descriptor number.
class Fd {
    int fd_ = -1;
public:
    Fd() noexcept = default;
    Fd(const Fd&) = delete;
    Fd& operator=(const Fd&) = delete;
    Fd(Fd&& other) noexcept : fd_(other.fd_) { other.fd_ = -1; }
    Fd& operator=(Fd&& other) noexcept {
        if(this != &other) {
            (void)close();
            fd_ = other.fd_;
            other.fd_ = -1;
        }
        return *this;
    }
    ~Fd() { (void)close(); }
    [[nodiscard]] bool valid() const noexcept { return fd_ >= 0; }
    [[nodiscard]] int get() const noexcept { return fd_; }
    void adopt(int fd) noexcept { fd_ = fd; }
    int close() noexcept {
        if(!valid()) return 0;
        const int fd = fd_;
        fd_ = -1;
        return cx_net_close(fd);
    }
};
inline SocketStatus close(Fd& fd,SocketResult& out) noexcept {
    if(!fd.valid()) return result(out,SocketStatus::ok);
    ++out.close_calls;
    const int rc = fd.close();
    out.close_error = rc;
    if(rc < 0) return native_failure(out,rc);
    if(rc != 0) return result(out,SocketStatus::invalid_result);
    return result(out,SocketStatus::ok);
}
}

class LoopbackListener;
class LoopbackStream {
    loopback_detail::Fd fd_;
    bool write_closed_ = false;
    friend class LoopbackListener;
    void adopt(int fd) noexcept {
        fd_.adopt(fd);
        write_closed_ = false;
    }
public:
    LoopbackStream() noexcept = default;
    LoopbackStream(const LoopbackStream&) = delete;
    LoopbackStream& operator=(const LoopbackStream&) = delete;
    LoopbackStream(LoopbackStream&& other) noexcept
        : fd_(static_cast<loopback_detail::Fd&&>(other.fd_)), write_closed_(other.write_closed_) {
        other.write_closed_ = false;
    }
    LoopbackStream& operator=(LoopbackStream&& other) noexcept {
        if(this != &other) {
            fd_ = static_cast<loopback_detail::Fd&&>(other.fd_);
            write_closed_ = other.write_closed_;
            other.write_closed_ = false;
        }
        return *this;
    }
    [[nodiscard]] bool valid() const noexcept { return fd_.valid(); }
    [[nodiscard]] SocketStatus wait(unsigned int events,int timeout_ms,SocketResult& out,
                                    bool canceled = false) noexcept {
        out = SocketResult{};
        return loopback_detail::wait(fd_.get(),events,timeout_ms,canceled,out);
    }
    // One actual readiness wait followed by one nonblocking receive.
    // Only positive bytes publish a new destination value. EOF, timeout,
    // would-block, cancellation or an error never overwrite prior bytes.
    [[nodiscard]] SocketStatus read(ByteBuffer& destination,int timeout_ms,SocketResult& out,
                                    bool canceled = false) noexcept {
        out = SocketResult{};
        if(!valid()) return loopback_detail::result(out,SocketStatus::invalid_handle);
        const int capacity = destination.capacity();
        if(capacity < 1 || capacity > 64 || !loopback_detail::timeout_valid(timeout_ms))
            return loopback_detail::result(out,SocketStatus::invalid_input);
        const SocketStatus ready = loopback_detail::wait(fd_.get(),1u,timeout_ms,canceled,out);
        if(ready != SocketStatus::ok) return ready;
        unsigned char bytes[64]{};
        ++out.io_calls;
        const int n = cx_net_recv(fd_.get(),bytes,static_cast<unsigned int>(capacity));
        if(n < 0) return loopback_detail::native_failure(out,n);
        if(n == 0) return loopback_detail::result(out,SocketStatus::eof);
        if(n > capacity) return loopback_detail::result(out,SocketStatus::invalid_result);
        ByteBuffer staged;
        for(int i=0;i<n;++i)
            if(!staged.try_append(bytes[i])) return loopback_detail::result(out,SocketStatus::invalid_result);
        if(!destination.try_replace(staged)) return loopback_detail::result(out,SocketStatus::invalid_result);
        out.transferred = static_cast<unsigned int>(n);
        return loopback_detail::result(out,SocketStatus::ok);
    }
    // One wait and one nonblocking send of the requested suffix. Advance
    // the caller-owned offset only by the actual returned byte count.
    // A fully consumed source is a successful zero-work operation.
    [[nodiscard]] SocketStatus write(const ByteBuffer& source,int offset,int timeout_ms,SocketResult& out,
                                     bool canceled = false) noexcept {
        out = SocketResult{};
        if(!valid() || write_closed_) return loopback_detail::result(out,SocketStatus::invalid_handle);
        if(offset < 0 || offset > source.size() || source.size() > 64 ||
           !loopback_detail::timeout_valid(timeout_ms)) return loopback_detail::result(out,SocketStatus::invalid_input);
        const int count = source.size()-offset;
        if(count == 0) return loopback_detail::result(out,SocketStatus::ok);
        unsigned char bytes[64]{};
        for(int i=0;i<count;++i) {
            unsigned int value = 0;
            if(!source.try_read(offset+i,value)) return loopback_detail::result(out,SocketStatus::invalid_result);
            bytes[i] = static_cast<unsigned char>(value);
        }
        const SocketStatus ready = loopback_detail::wait(fd_.get(),2u,timeout_ms,canceled,out);
        if(ready != SocketStatus::ok) return ready;
        ++out.io_calls;
        const int n = cx_net_send(fd_.get(),bytes,static_cast<unsigned int>(count));
        if(n < 0) return loopback_detail::native_failure(out,n);
        if(n == 0 || n > count) return loopback_detail::result(out,SocketStatus::invalid_result);
        out.transferred = static_cast<unsigned int>(n);
        return loopback_detail::result(out,SocketStatus::ok);
    }
    [[nodiscard]] SocketStatus shutdown_write(SocketResult& out) noexcept {
        out = SocketResult{};
        if(!valid()) return loopback_detail::result(out,SocketStatus::invalid_handle);
        if(write_closed_) return loopback_detail::result(out,SocketStatus::ok);
        ++out.io_calls;
        const int rc = cx_net_shutdown_write(fd_.get());
        if(rc < 0) return loopback_detail::native_failure(out,rc);
        if(rc != 0) return loopback_detail::result(out,SocketStatus::invalid_result);
        write_closed_ = true;
        return loopback_detail::result(out,SocketStatus::ok);
    }
    [[nodiscard]] SocketStatus close(SocketResult& out) noexcept {
        out = SocketResult{};
        write_closed_ = false;
        return loopback_detail::close(fd_,out);
    }
};

class LoopbackListener {
    loopback_detail::Fd fd_;
    unsigned int port_ = 0;
public:
    LoopbackListener() noexcept = default;
    LoopbackListener(const LoopbackListener&) = delete;
    LoopbackListener& operator=(const LoopbackListener&) = delete;
    LoopbackListener(LoopbackListener&& other) noexcept
        : fd_(static_cast<loopback_detail::Fd&&>(other.fd_)),port_(other.port_) { other.port_ = 0; }
    LoopbackListener& operator=(LoopbackListener&& other) noexcept {
        if(this != &other) {
            fd_ = static_cast<loopback_detail::Fd&&>(other.fd_);
            port_ = other.port_;
            other.port_ = 0;
        }
        return *this;
    }
    [[nodiscard]] bool valid() const noexcept { return fd_.valid(); }
    [[nodiscard]] unsigned int port() const noexcept { return port_; }
    [[nodiscard]] SocketStatus open(SocketResult& out) noexcept {
        out = SocketResult{};
        if(valid()) return loopback_detail::result(out,SocketStatus::invalid_handle);
        unsigned int port = 0;
        ++out.io_calls;
        const int fd = cx_net_listen(&port);
        if(fd < 0) return loopback_detail::native_failure(out,fd);
        if(port == 0u || port > 65535u) {
            fd_.adopt(fd);
            (void)loopback_detail::close(fd_,out);
            return loopback_detail::result(out,SocketStatus::invalid_result);
        }
        fd_.adopt(fd);
        port_ = port;
        return loopback_detail::result(out,SocketStatus::ok);
    }
    // There is deliberately no address/port argument. The concrete
    // provider validates this same live loopback listener handle.
    [[nodiscard]] SocketStatus connect(LoopbackStream& destination,int timeout_ms,SocketResult& out) noexcept {
        out = SocketResult{};
        if(!valid() || destination.valid()) return loopback_detail::result(out,SocketStatus::invalid_handle);
        if(!loopback_detail::timeout_valid(timeout_ms)) return loopback_detail::result(out,SocketStatus::invalid_input);
        ++out.io_calls;
        const int fd = cx_net_connect(fd_.get(),static_cast<unsigned int>(timeout_ms));
        if(fd < 0) return loopback_detail::native_failure(out,fd);
        destination.adopt(fd);
        return loopback_detail::result(out,SocketStatus::ok);
    }
    [[nodiscard]] SocketStatus accept(LoopbackStream& destination,int timeout_ms,SocketResult& out) noexcept {
        out = SocketResult{};
        if(!valid() || destination.valid()) return loopback_detail::result(out,SocketStatus::invalid_handle);
        if(!loopback_detail::timeout_valid(timeout_ms)) return loopback_detail::result(out,SocketStatus::invalid_input);
        ++out.io_calls;
        const int fd = cx_net_accept(fd_.get(),static_cast<unsigned int>(timeout_ms));
        if(fd < 0) return loopback_detail::native_failure(out,fd);
        destination.adopt(fd);
        return loopback_detail::result(out,SocketStatus::ok);
    }
    [[nodiscard]] SocketStatus close(SocketResult& out) noexcept {
        out = SocketResult{};
        port_ = 0;
        return loopback_detail::close(fd_,out);
    }
};
}
