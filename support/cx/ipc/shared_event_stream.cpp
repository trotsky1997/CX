// SPDX-License-Identifier: Apache-2.0
#include "shared_event_stream.hpp"
#include <algorithm>
#include <array>
#include <limits>
#include <vector>

namespace cx::ipc::event_stream_detail {
namespace {
constexpr std::array<std::byte, 4> magic{
    std::byte{0x43}, std::byte{0x58}, std::byte{0x45}, std::byte{0x56}};
constexpr std::uint8_t envelope_version = 1;

void put_u32(std::span<std::byte> bytes, std::size_t offset, std::uint32_t value) noexcept {
    for (unsigned i = 0; i != 4; ++i)
        bytes[offset + i] = static_cast<std::byte>((value >> (8 * i)) & 0xffu);
}

std::uint32_t get_u32(::cx::Bytes bytes, std::size_t offset) noexcept {
    std::uint32_t value = 0;
    for (unsigned i = 0; i != 4; ++i)
        value |= std::to_integer<std::uint32_t>(bytes[offset + i]) << (8 * i);
    return value;
}
} // namespace

bool valid_encoding(EventEncoding encoding) noexcept {
    return encoding == EventEncoding::json || encoding == EventEncoding::capnp;
}

// Header: magic[4], envelope version[1], encoding[1], reserved[2],
// event type[4], schema version[4], payload length[4]. Integers are LE.
EventResult<::cx::Buffer> pack(EventSchema schema, EventEncoding encoding, ::cx::Bytes payload) {
    if (!schema.type || !schema.version || !valid_encoding(encoding))
        return fail(EventStreamFault::invalid_configuration);
    if (payload.size() > schema.max_payload ||
        payload.size() > std::numeric_limits<std::uint32_t>::max() ||
        payload.size() > std::numeric_limits<std::size_t>::max() - header_size)
        return fail(EventStreamFault::payload_too_large);
    std::vector<std::byte> bytes(header_size + payload.size());
    std::copy(magic.begin(), magic.end(), bytes.begin());
    bytes[4] = static_cast<std::byte>(envelope_version);
    bytes[5] = static_cast<std::byte>(encoding);
    put_u32(bytes, 8, schema.type);
    put_u32(bytes, 12, schema.version);
    put_u32(bytes, 16, static_cast<std::uint32_t>(payload.size()));
    std::copy(payload.begin(), payload.end(), bytes.begin() + header_size);
    return ::cx::Buffer::copy(::cx::Bytes{bytes.data(), bytes.size()});
}

EventResult<::cx::Bytes> unpack(EventSchema schema, EventEncoding encoding, ::cx::Bytes bytes) {
    if (!schema.type || !schema.version || !valid_encoding(encoding))
        return fail(EventStreamFault::invalid_configuration);
    if (bytes.size() < header_size || !std::equal(magic.begin(), magic.end(), bytes.begin()))
        return fail(EventStreamFault::malformed_envelope);
    if (bytes[4] != static_cast<std::byte>(envelope_version) ||
        bytes[6] != std::byte{} || bytes[7] != std::byte{})
        return fail(EventStreamFault::unsupported_envelope);
    const auto length = get_u32(bytes, 16);
    if (length > schema.max_payload) return fail(EventStreamFault::payload_too_large);
    if (bytes.size() - header_size != length) return fail(EventStreamFault::malformed_envelope);
    if (bytes[5] != static_cast<std::byte>(encoding)) return fail(EventStreamFault::unexpected_encoding);
    if (get_u32(bytes, 8) != schema.type) return fail(EventStreamFault::unexpected_event_type);
    if (get_u32(bytes, 12) != schema.version) return fail(EventStreamFault::unsupported_event_version);
    return bytes.subspan(header_size);
}

} // namespace cx::ipc::event_stream_detail
