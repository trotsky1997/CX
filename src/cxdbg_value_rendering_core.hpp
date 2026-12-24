// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cxdbg_values.hpp"
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>

namespace cx::debug {

enum class ScalarKind { signed_integer, unsigned_integer, boolean, floating };
enum class ByteOrder { little, big };
enum class ByteState { available, unavailable, optimized_out };
enum class CaseKind { scalar, empty, unavailable, optimized_out };

struct ScalarLayout {
    ScalarKind kind = ScalarKind::unsigned_integer;
    std::size_t offset = 0;
    std::size_t size = 1;
};

struct TaggedCase {
    std::uint64_t tag = 0;
    std::string name;
    CaseKind kind = CaseKind::empty;
    ScalarLayout scalar;
};

// Offsets are relative to the beginning of the supplied object. Tags are
// unsigned integers of 1 through 8 bytes. Only the selected case is read.
struct TaggedLayout {
    std::size_t object_size = 0;
    std::size_t tag_offset = 0;
    std::size_t tag_size = 1;
    ByteOrder byte_order = ByteOrder::little;
    std::optional<TaggedCase> first;
    std::optional<TaggedCase> second;
};

// Local bytes only. An empty states span marks every supplied byte available.
// Otherwise states[i] describes bytes[i]; absent states are unavailable.
// A short bytes span represents a partially captured object.
struct LocalDebugBytes {
    std::span<const std::byte> bytes;
    std::span<const ByteState> states;
};

// Returns an aggregate with state, and when known, tag and case. Scalar
// payloads appear as value. Invalid layouts and unknown tags remain explicit.
// No address, process, file, or memory-reader interface is accepted.
Value render_tagged_scalar(std::string name, const TaggedLayout& layout,
                           LocalDebugBytes local);

} // namespace cx::debug
