// SPDX-License-Identifier: Apache-2.0
#include <cx/core/buffer.hpp>
#include <array>
#include <limits>
#include <memory_resource>
#include <cassert>
#include <type_traits>
#include <utility>

static_assert(!std::is_copy_constructible_v<cx::Buffer>);
static_assert(std::is_nothrow_move_constructible_v<cx::Buffer>);
static_assert(std::is_nothrow_move_assignable_v<cx::Buffer>);
static_assert(std::same_as<decltype(std::declval<cx::Buffer &>().bytes()), cx::MutableBytes>);
static_assert(std::same_as<decltype(std::declval<const cx::Buffer &>().bytes()), cx::Bytes>);
template<class T> concept temporary_bytes = requires(T value) { std::move(value).bytes(); };
static_assert(!temporary_bytes<cx::Buffer>);
static_assert(!temporary_bytes<const cx::Buffer>);

int main() {
    std::pmr::monotonic_buffer_resource source_resource;
    std::pmr::monotonic_buffer_resource target_resource;
    auto backing=cx::Buffer::with_size(8,source_resource);
    backing.bytes()[0]=std::byte{9};
    auto local=backing.clone();
    auto remote=backing.clone(target_resource);
    assert(&local.resource()==&source_resource && &remote.resource()==&target_resource);
    assert(local.bytes()[0]==std::byte{9} && remote.bytes()[0]==std::byte{9});
#ifndef CX_BUFFER_STRICT
    remote=std::move(local);
    assert(&remote.resource()==&source_resource && local.empty());
#endif
    
    const std::array source{std::byte{0}, std::byte{0xff}, std::byte{0x41}};
    auto owned = cx::Buffer::copy(source);
    if (owned.size() != 3 || owned.bytes()[1] != std::byte{0xff}) return 1;
    auto independent = owned.clone();
    independent.bytes()[0] = std::byte{7};
    if (owned.bytes()[0] != std::byte{0}) return 2;
    auto moved = std::move(owned);
#ifdef CX_BUFFER_STRICT
    owned = cx::Buffer{};
#endif
    if (!owned.empty() || moved.size() != 3) return 3;
#ifndef CX_BUFFER_STRICT
    moved = std::move(moved);
#endif
    if (moved.size() != 3) return 4;
    cx::Buffer destination;
    destination = std::move(moved);
#ifdef CX_BUFFER_STRICT
    moved = cx::Buffer{};
#endif
    if (!moved.empty() || destination.size() != 3) return 5;
    destination.reserve(32);
    if (destination.size() != 3 || destination.capacity() < 32) return 6;
    destination.resize(8);
    if (destination.bytes()[7] != std::byte{0}) return 7;
    const auto &immutable = destination;
    if (immutable.bytes().size() != 8 || immutable.bytes()[1] != std::byte{0xff}) return 8;
    auto empty = cx::Buffer::copy(cx::Bytes{});
    if (!empty.empty()) return 9;
    auto zeroed = cx::Buffer::with_size(4);
    for (auto byte : zeroed.bytes()) if (byte != std::byte{0}) return 10;
    zeroed.clear();
    if (!zeroed.empty()) return 11;
    auto slice = destination.copy_slice(1, 2);
    if (!slice || slice->size() != 2 || slice->bytes()[0] != std::byte{0xff} ||
        slice->bytes()[1] != std::byte{0x41}) return 12;
    slice->bytes()[0] = std::byte{0};
    if (destination.bytes()[1] != std::byte{0xff}) return 13;
    auto endpoint = destination.copy_slice(destination.size(), 0);
    if (!endpoint || !endpoint->empty()) return 14;
    auto beyond = destination.copy_slice(destination.size() + 1, 0);
    if (beyond || beyond.error().kind() != cx::ErrorCode::out_of_range ||
        beyond.error().operation_id() != cx::CoreOperation::slice) return 15;
    auto huge = destination.copy_slice(1, (std::numeric_limits<std::size_t>::max)());
    if (huge || huge.error().operation_id() != cx::CoreOperation::slice) return 16;
    auto huge_offset = destination.copy_slice((std::numeric_limits<std::size_t>::max)(), 2);
    if (huge_offset || huge_offset.error().kind() != cx::ErrorCode::out_of_range) return 17;
    auto empty_range = empty.copy_slice(0, 0);
    if (!empty_range || !empty_range->empty()) return 18;
    destination.clear();
    if (slice->size() != 2 || slice->bytes()[1] != std::byte{0x41}) return 19;
    return 0;
}
