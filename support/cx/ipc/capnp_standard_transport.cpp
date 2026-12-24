// SPDX-License-Identifier: Apache-2.0
#include "capnp_standard_transport.hpp"
#include <algorithm>
#include <array>
#include <utility>

namespace cx::ipc {
namespace {
namespace cap = ::cx::model::capnp::impl;
namespace rpc = ::cx::model::capnp::rpc::standard;
using Clock = std::chrono::steady_clock;
using Milliseconds = std::chrono::milliseconds;

Error wire_error(const cap::Error& e, const char* operation) {
    return {e.kind == cap::ErrorCode::limit ? ErrorCode::limit : ErrorCode::invalid_frame,
            operation, std::string(e.message)};
}

// Avoid overflowing the clock duration for very large caller timeouts.
class Deadline {
    Clock::time_point start_ = Clock::now();
    Milliseconds timeout_;
public:
    explicit Deadline(Milliseconds timeout) : timeout_(timeout) {}
    Result<Milliseconds> remaining(std::stop_token stop, const char* operation) const {
        if (stop.stop_requested())
            return std::unexpected(Error{ErrorCode::interrupted, operation, "Operation canceled"});
        auto elapsed = std::chrono::duration_cast<Milliseconds>(Clock::now() - start_);
        if (timeout_.count() <= 0 || elapsed >= timeout_)
            return std::unexpected(Error{ErrorCode::timeout, operation, "Operation deadline expired"});
        return timeout_ - elapsed;
    }
};
}

struct CapnpStandardTransport::Impl {
    Connection connection;
    cap::Limits limits;
    cap::FrameDecoder decoder;
    Impl(Connection c, cap::Limits l)
        : connection(std::move(c)), limits(l), decoder(false, l) {}
};

CapnpStandardTransport::CapnpStandardTransport(std::unique_ptr<Impl> p) : impl_(std::move(p)) {}
CapnpStandardTransport::~CapnpStandardTransport() = default;
CapnpStandardTransport::CapnpStandardTransport(CapnpStandardTransport&&) noexcept = default;
CapnpStandardTransport& CapnpStandardTransport::operator=(CapnpStandardTransport&&) noexcept = default;

Result<CapnpStandardTransport> CapnpStandardTransport::from_connection(Connection c, cap::Limits limits) {
    if (!c.open())
        return std::unexpected(Error{ErrorCode::closed, "capnp.attach", "Connection is closed"});
    if (limits.max_message_bytes < 16 || limits.max_segments == 0 || limits.max_segment_words == 0)
        return std::unexpected(Error{ErrorCode::limit, "capnp.attach", "Invalid frame limits"});
    return CapnpStandardTransport(std::make_unique<Impl>(std::move(c), limits));
}

bool CapnpStandardTransport::open() const noexcept {
    return impl_ && impl_->connection.open();
}
void CapnpStandardTransport::close() noexcept {
    if (impl_) impl_->connection.close();
}

Result<void> CapnpStandardTransport::send(const rpc::Message& message, Milliseconds timeout,
                                         std::stop_token stop) {
    if (!open()) return std::unexpected(Error{ErrorCode::closed, "capnp.send", "Connection is closed"});
    Deadline deadline(timeout);
    auto frame = rpc::encode_message(message, impl_->limits);
    if (!frame) return std::unexpected(wire_error(frame.error(), "capnp.encode"));
    auto bytes = frame->bytes();
    std::size_t offset = 0;
    while (offset < bytes.size()) {
        auto remaining = deadline.remaining(stop, "capnp.send");
        if (!remaining) {
            if (offset) close();
            return std::unexpected(remaining.error());
        }
        auto written = impl_->connection.write_some_for(bytes.subspan(offset), *remaining, stop);
        if (!written) {
            // An I/O failure may leave the stream in an uncertain state.
            close();
            return std::unexpected(written.error());
        }
        if (*written == 0 || *written > bytes.size() - offset) {
            close();
            return std::unexpected(Error{ErrorCode::closed, "capnp.send", "Stream made no valid write progress"});
        }
        offset += *written;
    }
    return {};
}

Result<rpc::Message> CapnpStandardTransport::receive(Milliseconds timeout, std::stop_token stop) {
    if (!open()) return std::unexpected(Error{ErrorCode::closed, "capnp.receive", "Connection is closed"});
    Deadline deadline(timeout);
    std::array<std::byte, 4096> scratch{};
    for (;;) {
        if (stop.stop_requested())
            return std::unexpected(Error{ErrorCode::interrupted, "capnp.receive", "Operation canceled"});
        auto frame = impl_->decoder.next();
        if (!frame) {
            auto error = wire_error(frame.error(), "capnp.frame");
            close();
            return std::unexpected(std::move(error));
        }
        if (*frame) {
            auto message = rpc::decode_message((*frame)->bytes(), impl_->limits);
            if (!message) {
                auto error = wire_error(message.error(), "capnp.decode");
                close();
                return std::unexpected(std::move(error));
            }
            return std::move(*message);
        }
        auto remaining = deadline.remaining(stop, "capnp.receive");
        if (!remaining) return std::unexpected(remaining.error());
        // Limit each read to the configured maximum frame size as well as
        // the fixed scratch allocation. FrameDecoder checks the frame table.
        auto capacity = std::min(scratch.size(), impl_->limits.max_message_bytes);
        auto count = impl_->connection.read_some_for(::cx::MutableBytes(scratch.data(), capacity), *remaining, stop);
        if (!count) {
            auto error = count.error();
            if (error.code != ErrorCode::timeout && error.code != ErrorCode::interrupted) close();
            return std::unexpected(std::move(error));
        }
        if (*count == 0) {
            auto ended = impl_->decoder.finish_input();
            if (!ended) {
                auto error = wire_error(ended.error(), "capnp.eof");
                close();
                return std::unexpected(std::move(error));
            }
            auto tail = impl_->decoder.next();
            if (!tail || impl_->decoder.buffered_bytes() != 0) {
                auto error = !tail ? wire_error(tail.error(), "capnp.eof")
                    : Error{ErrorCode::invalid_frame, "capnp.eof", "Incomplete frame at EOF"};
                close();
                return std::unexpected(std::move(error));
            }
            if (*tail) {
                auto message = rpc::decode_message((*tail)->bytes(), impl_->limits);
                if (!message) {
                    auto error = wire_error(message.error(), "capnp.decode");
                    close();
                    return std::unexpected(std::move(error));
                }
                close();
                return std::move(*message);
            }
            close();
            return std::unexpected(Error{ErrorCode::closed, "capnp.eof", "Peer closed the stream"});
        }
        if (*count > capacity) {
            close();
            return std::unexpected(Error{ErrorCode::system, "capnp.receive", "Invalid read count"});
        }
        auto fed = impl_->decoder.feed(::cx::Bytes(scratch.data(), *count));
        if (!fed) {
            auto error = wire_error(fed.error(), "capnp.feed");
            close();
            return std::unexpected(std::move(error));
        }
    }
}
} // namespace cx::ipc
