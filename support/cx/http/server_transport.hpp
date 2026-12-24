// SPDX-License-Identifier: Apache-2.0
#pragma once

#ifndef CX_HTTP_BUILDING_MODULE
#include <cx/net/tcp.hpp>
#include <chrono>
#include <concepts>
#include <cstddef>
#include <functional>
#include <memory>
#include <type_traits>
#endif

namespace cx::http {

// A borrowed transport. The stream must outlive all copies of the wrapper
// and any operations performed through them.
class ServerTransport {
public:
    template<class Stream>
        requires (!std::same_as<std::remove_cvref_t<Stream>, ServerTransport>) &&
            requires(Stream& stream, MutableBytes input, Bytes output,
                     std::chrono::milliseconds timeout) {
                { stream.read_some(input) } -> std::same_as<Result<io::Read, net::NetError>>;
                { stream.write_some(output) } -> std::same_as<Result<std::size_t, net::NetError>>;
                { stream.set_read_timeout(timeout) } -> std::same_as<Result<void, net::NetError>>;
                { stream.set_write_timeout(timeout) } -> std::same_as<Result<void, net::NetError>>;
                { stream.shutdown_write() } -> std::same_as<Result<void, net::NetError>>;
                { stream.close() } -> std::same_as<Result<void, net::NetError>>;
            }
    explicit ServerTransport(Stream& stream)
        : read_([ptr = std::addressof(stream)](MutableBytes data) { return ptr->read_some(data); }),
          write_([ptr = std::addressof(stream)](Bytes data) { return ptr->write_some(data); }),
          read_timeout_([ptr = std::addressof(stream)](std::chrono::milliseconds timeout) {
              return ptr->set_read_timeout(timeout);
          }),
          write_timeout_([ptr = std::addressof(stream)](std::chrono::milliseconds timeout) {
              return ptr->set_write_timeout(timeout);
          }),
          shutdown_([ptr = std::addressof(stream)] { return ptr->shutdown_write(); }),
          close_([ptr = std::addressof(stream)] { return ptr->close(); }) {}

    Result<io::Read, net::NetError> read_some(MutableBytes data) { return read_(data); }
    Result<std::size_t, net::NetError> write_some(Bytes data) { return write_(data); }
    Result<void, net::NetError> set_read_timeout(std::chrono::milliseconds timeout) {
        return read_timeout_(timeout);
    }
    Result<void, net::NetError> set_write_timeout(std::chrono::milliseconds timeout) {
        return write_timeout_(timeout);
    }
    Result<void, net::NetError> shutdown_write() { return shutdown_(); }
    Result<void, net::NetError> close() { return close_(); }

private:
    std::function<Result<io::Read, net::NetError>(MutableBytes)> read_;
    std::function<Result<std::size_t, net::NetError>(Bytes)> write_;
    std::function<Result<void, net::NetError>(std::chrono::milliseconds)> read_timeout_;
    std::function<Result<void, net::NetError>(std::chrono::milliseconds)> write_timeout_;
    std::function<Result<void, net::NetError>()> shutdown_;
    std::function<Result<void, net::NetError>()> close_;
};

} // namespace cx::http
