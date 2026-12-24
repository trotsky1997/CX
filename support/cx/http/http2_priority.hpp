// SPDX-License-Identifier: Apache-2.0
#pragma once

#ifndef CX_HTTP_BUILDING_MODULE
#include <cx/http/http2_connection.hpp>
#include <cstddef>
#include <cstdint>
#include <vector>
#endif

namespace cx::http {

inline constexpr std::uint8_t http2_priority_frame_type = 0x2;

struct Http2Priority {
    std::uint32_t stream_id = 0;
    std::uint32_t dependency = 0;
    bool exclusive = false;
    // The wire value is stored as the protocol weight, in the range 1..256.
    std::uint16_t weight = 16;
};

// PRIORITY payload errors are reported using the connection's existing result
// model. Malformed frame shape is a frame_size_error; self-dependency is a
// protocol_error on the affected stream.
Result<Http2Priority, Http2ConnectionError>
decode_http2_priority(const Http2Frame&);

Result<Http2Frame, Http2ConnectionError>
encode_http2_priority(const Http2Priority&);

// A bounded dependency tree. Stream zero is the implicit root and is never
// stored as a node. Missing dependency nodes are created as placeholders.
class Http2PriorityTree {
public:
    explicit Http2PriorityTree(std::size_t max_nodes = 1024) noexcept;

    Result<void, Http2ConnectionError> reprioritize(const Http2Priority&);
    void remove(std::uint32_t stream_id) noexcept;
    bool contains(std::uint32_t stream_id) const noexcept;
    std::size_t size() const noexcept;
    Result<Http2Priority, Http2ConnectionError>
    get(std::uint32_t stream_id) const;

private:
    struct Node {
        std::uint32_t id = 0;
        std::uint32_t parent = 0;
        std::uint16_t weight = 16;
    };
    std::vector<Node> nodes_;
    std::size_t max_nodes_;
    std::size_t find(std::uint32_t) const noexcept;
    bool ensure(std::uint32_t) noexcept;
    void erase_at(std::size_t) noexcept;
};

} // namespace cx::http
