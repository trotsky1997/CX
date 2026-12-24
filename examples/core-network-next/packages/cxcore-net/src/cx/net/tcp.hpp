#pragma once
// SPDX-License-Identifier: Apache-2.0

#ifndef CX_NET_BUILDING_MODULE
#include "cx/net/endpoint.hpp"
#include "cx/net/error.hpp"
#include "cx/core/prelude.hpp"
#endif

#include <cstddef>
#include <memory>

namespace cx::net {

class TcpStream {
public:
    TcpStream() noexcept;
    ~TcpStream();
    TcpStream(TcpStream&&) noexcept;
    TcpStream& operator=(TcpStream&&) noexcept;
    TcpStream(const TcpStream&) = delete;
    TcpStream& operator=(const TcpStream&) = delete;

    Result<io::Read, NetError> read_some(MutableBytes);
    Result<std::size_t, NetError> write_some(Bytes);
    Result<void, NetError> shutdown_write();
    Result<void, NetError> close();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    explicit TcpStream(std::unique_ptr<Impl>) noexcept;
    friend Result<TcpStream, NetError> connect(Endpoint);
    friend class Listener;
};

class Listener {
public:
    Listener() noexcept;
    ~Listener();
    Listener(Listener&&) noexcept;
    Listener& operator=(Listener&&) noexcept;
    Listener(const Listener&) = delete;
    Listener& operator=(const Listener&) = delete;

    Result<TcpStream, NetError> accept();
    Result<Endpoint, NetError> local_endpoint() const;
    Result<void, NetError> close();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    explicit Listener(std::unique_ptr<Impl>) noexcept;
    friend Result<Listener, NetError> listen(Endpoint, int);
};

Result<TcpStream, NetError> connect(Endpoint endpoint);
Result<Listener, NetError> listen(Endpoint endpoint, int backlog = 128);

} // namespace cx::net
