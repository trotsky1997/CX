// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "capnp_rpc_wire_contract.hpp"
#include <cstddef>
#include <cstdint>
#include <optional>
#include <unordered_map>

namespace cx::model::capnp::rpc::standard {

// Connection-local state. Calls must be serialized by the connection owner.
// Handles protect local operations against reuse of a wire ID. Incoming wire
// messages contain only IDs and must be delivered in transport order.
class Questions {
public:
    enum class Error { none, stale, duplicate, closed, capacity, invalid };
    enum class Direction { outgoing, incoming };
    struct Handle {
        std::uint32_t id = 0;
        std::uint64_t generation = 0;
        Direction direction = Direction::outgoing;
    };
    struct State {
        bool returned = false;
        bool finished = false;
        bool cancelled = false;
        bool no_finish_needed = false;
    };
    struct Reservation {
        Error error = Error::none;
        std::optional<Handle> handle;
        explicit operator bool() const { return error == Error::none && handle.has_value(); }
    };

    explicit Questions(std::size_t max_outgoing, std::size_t max_incoming);
    Questions(const Questions&) = delete;
    Questions& operator=(const Questions&) = delete;

    // Reserve before sending a Bootstrap or Call. Explicit IDs are also supported.
    [[nodiscard]] Reservation reserve();
    [[nodiscard]] Reservation reserve(std::uint32_t id);
    // Begin an answer when a Bootstrap or Call is received.
    [[nodiscard]] Reservation begin(const Bootstrap&);
    [[nodiscard]] Reservation begin(const Call&);

    // Observe incoming wire messages. IDs are interpreted in their respective
    // direction even when both peers have used the same numeric ID.
    [[nodiscard]] Error receive(const Return&);
    [[nodiscard]] Error receive(const Finish&);

    // Record successful transmission of the corresponding wire message.
    [[nodiscard]] Error sent(Handle, const Finish&);
    [[nodiscard]] Error sent(Handle, const Return&);
    // Request local cancellation. Does not fabricate a Return or a Finish.
    [[nodiscard]] Error cancel(Handle);
    [[nodiscard]] std::optional<State> state(Handle) const;
    [[nodiscard]] std::size_t outgoing_count() const;
    [[nodiscard]] std::size_t incoming_count() const;
    void close();
    [[nodiscard]] bool closed() const { return closed_; }

private:
    struct Entry { std::uint64_t generation; State state; };
    using Table = std::unordered_map<std::uint32_t, Entry>;
    Table outgoing_, incoming_;
    std::size_t max_outgoing_, max_incoming_;
    std::uint32_t next_id_ = 0;
    std::uint64_t next_generation_ = 1;
    bool closed_ = false;

    Reservation insert(std::uint32_t, Direction);
    Table& table(Direction);
    const Table& table(Direction) const;
    Entry* lookup(Handle);
    static void retire_if_complete(Table&, std::uint32_t);
};

} // namespace cx::model::capnp::rpc::standard
