#pragma once
// SPDX-License-Identifier: Apache-2.0

#ifndef CX_NET_BUILDING_MODULE
#include "cx/net/endpoint.hpp"
#include "cx/net/error.hpp"
#include "cx/core/prelude.hpp"
#endif

#include <cstddef>
#include <chrono>
#include <memory>

namespace cx::net {

struct DatagramRead {
    std::size_t count = 0;
    Endpoint source;
    bool truncated = false;
    bool original_length_known = false;
    std::size_t original_length = 0;
};

class DatagramSocket {
public:
    DatagramSocket() noexcept;
    ~DatagramSocket();
    DatagramSocket(DatagramSocket&&) noexcept;
    DatagramSocket& operator=(DatagramSocket&&) noexcept;
    DatagramSocket(const DatagramSocket&) = delete;
    DatagramSocket& operator=(const DatagramSocket&) = delete;

    Result<std::size_t, NetError> send_to(Bytes, Endpoint destination);
    Result<DatagramRead, NetError> recv_from(MutableBytes);
    Result<void, NetError> set_read_timeout(std::chrono::milliseconds);
    Result<void, NetError> set_write_timeout(std::chrono::milliseconds);
    Result<Endpoint, NetError> local_endpoint() const;
    Result<void, NetError> close();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    explicit DatagramSocket(std::unique_ptr<Impl>) noexcept;
    friend Result<DatagramSocket, NetError> bind_udp(Endpoint);
};

Result<DatagramSocket, NetError> bind_udp(Endpoint endpoint);

} // namespace cx::net
