// SPDX-License-Identifier: Apache-2.0
#include <cx/http/http2_priority.hpp>

#ifndef CX_HTTP_BUILDING_MODULE
#include <algorithm>
#include <limits>
#endif

namespace cx::http {
namespace {
constexpr std::uint32_t max_stream_id = 0x7fffffffu;

std::unexpected<Http2ConnectionError> connection_error(Http2ConnectionErrorCode code,
                                      std::uint32_t stream = 0) noexcept {
    return std::unexpected(Http2ConnectionError{code, stream});
}
}

Result<Http2Priority, Http2ConnectionError>
decode_http2_priority(const Http2Frame& frame) {
    if (frame.type != http2_priority_frame_type || frame.payload.size() != 5 ||
        frame.stream_id == 0 || frame.stream_id > max_stream_id) {
        return connection_error(Http2ConnectionErrorCode::frame_size_error,
                                frame.stream_id);
    }
    const auto* p = frame.payload.data();
    const auto b0 = std::to_integer<std::uint8_t>(p[0]);
    const auto b1 = std::to_integer<std::uint8_t>(p[1]);
    const auto b2 = std::to_integer<std::uint8_t>(p[2]);
    const auto b3 = std::to_integer<std::uint8_t>(p[3]);
    const auto wire_dependency = (static_cast<std::uint32_t>(b0 & 0x7fu) << 24) |
        (static_cast<std::uint32_t>(b1) << 16) |
        (static_cast<std::uint32_t>(b2) << 8) | static_cast<std::uint32_t>(b3);
    const auto dependency = wire_dependency & max_stream_id;
    if (dependency == frame.stream_id) {
        return connection_error(Http2ConnectionErrorCode::protocol_error,
                                frame.stream_id);
    }
    return Http2Priority{frame.stream_id, dependency, (b0 & 0x80u) != 0,
        static_cast<std::uint16_t>(std::to_integer<std::uint8_t>(p[4])) + 1u};
}

Result<Http2Frame, Http2ConnectionError>
encode_http2_priority(const Http2Priority& priority) {
    if (priority.stream_id == 0 || priority.stream_id > max_stream_id ||
        priority.dependency > max_stream_id || priority.weight < 1 ||
        priority.weight > 256) {
        return connection_error(Http2ConnectionErrorCode::protocol_error,
                                priority.stream_id);
    }
    if (priority.stream_id == priority.dependency) {
        return connection_error(Http2ConnectionErrorCode::protocol_error,
                                priority.stream_id);
    }
    const auto dependency = priority.dependency |
        (priority.exclusive ? 0x80000000u : 0u);
    Http2Frame frame;
    frame.type = http2_priority_frame_type;
    frame.stream_id = priority.stream_id;
    frame.payload = {
        static_cast<std::byte>((dependency >> 24) & 0xffu),
        static_cast<std::byte>((dependency >> 16) & 0xffu),
        static_cast<std::byte>((dependency >> 8) & 0xffu),
        static_cast<std::byte>(dependency & 0xffu),
        static_cast<std::byte>(priority.weight - 1u)
    };
    return frame;
}

Http2PriorityTree::Http2PriorityTree(std::size_t max_nodes) noexcept
    : max_nodes_(max_nodes) {}

std::size_t Http2PriorityTree::find(std::uint32_t id) const noexcept {
    for (std::size_t i = 0; i < nodes_.size(); ++i)
        if (nodes_[i].id == id) return i;
    return nodes_.size();
}

bool Http2PriorityTree::ensure(std::uint32_t id) noexcept {
    if (id == 0 || id > max_stream_id) return id == 0;
    if (find(id) != nodes_.size()) return true;
    if (nodes_.size() >= max_nodes_) return false;
    nodes_.push_back(Node{id, 0, 16});
    return true;
}

Result<void, Http2ConnectionError>
Http2PriorityTree::reprioritize(const Http2Priority& p) {
    if (p.stream_id == 0 || p.stream_id > max_stream_id ||
        p.dependency > max_stream_id || p.weight < 1 || p.weight > 256 ||
        p.stream_id == p.dependency) {
        return connection_error(Http2ConnectionErrorCode::protocol_error,
                                p.stream_id);
    }
    // Account for both possibly new nodes before changing tree relationships.
    const std::size_t additions = (find(p.stream_id) == nodes_.size() ? 1u : 0u) +
        (p.dependency != 0 && find(p.dependency) == nodes_.size() ? 1u : 0u);
    if (additions > max_nodes_ - std::min(max_nodes_, nodes_.size()))
        return connection_error(Http2ConnectionErrorCode::stream_limit, p.stream_id);
    ensure(p.stream_id);
    if (p.dependency != 0) ensure(p.dependency);

    const auto subject = find(p.stream_id);
    const auto dependency = p.dependency == 0 ? nodes_.size() : find(p.dependency);
    const auto old_parent = nodes_[subject].parent;

    // If dependency is in the subject's subtree, first move it to the
    // subject's former parent to avoid creating a cycle.
    bool dependency_descendant = false;
    if (p.dependency != 0) {
        auto cursor = dependency;
        while (cursor != nodes_.size()) {
            if (cursor == subject) { dependency_descendant = true; break; }
            const auto parent = nodes_[cursor].parent;
            cursor = parent == 0 ? nodes_.size() : find(parent);
        }
    }
    if (dependency_descendant) nodes_[dependency].parent = old_parent;

    if (p.exclusive && p.dependency != 0) {
        for (auto& node : nodes_) {
            if (node.id != p.stream_id && node.id != p.dependency &&
                node.parent == p.dependency) node.parent = p.stream_id;
        }
    }
    nodes_[subject].parent = p.dependency;
    nodes_[subject].weight = p.weight;
    return {};
}

void Http2PriorityTree::erase_at(std::size_t index) noexcept {
    const auto id = nodes_[index].id;
    const auto parent = nodes_[index].parent;
    for (auto& node : nodes_) if (node.parent == id) node.parent = parent;
    nodes_.erase(nodes_.begin() + static_cast<std::ptrdiff_t>(index));
}

void Http2PriorityTree::remove(std::uint32_t id) noexcept {
    const auto index = find(id);
    if (index != nodes_.size()) erase_at(index);
}

bool Http2PriorityTree::contains(std::uint32_t id) const noexcept {
    return find(id) != nodes_.size();
}

std::size_t Http2PriorityTree::size() const noexcept { return nodes_.size(); }

Result<Http2Priority, Http2ConnectionError>
Http2PriorityTree::get(std::uint32_t id) const {
    const auto index = find(id);
    if (index == nodes_.size())
        return connection_error(Http2ConnectionErrorCode::stream_closed, id);
    return Http2Priority{id, nodes_[index].parent, false, nodes_[index].weight};
}

} // namespace cx::http
