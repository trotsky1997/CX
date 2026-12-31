// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/json_profile.hpp>
#include <cstddef>

namespace cx::capnp_cli_schema_projection {
using Json = nlohmann::json;

namespace location_detail {

template<class Location>
struct Entry {
    const char* field;
    const char* key;
    std::size_t key_size;
    std::size_t offset;
    std::size_t Location::*member;
};

constexpr bool equal(const char* left, const char* right) {
    while (*left && *left == *right) { ++left; ++right; }
    return *left == *right;
}

template<class Location, std::size_t N>
constexpr bool unique_keys(const Entry<Location> (&fields)[N]) {
    for (std::size_t i = 0; i < N; ++i) {
        if (!fields[i].key_size) return false;
        for (std::size_t n = 0; n < fields[i].key_size; ++n)
            if (!fields[i].key[n]) return false;
        for (std::size_t j = 0; j < i; ++j)
            if (equal(fields[i].key, fields[j].key)) return false;
    }
    return true;
}

template<class Location, std::size_t N>
constexpr bool unique_members(const Entry<Location> (&fields)[N]) {
    for (std::size_t i = 0; i < N; ++i)
        for (std::size_t j = 0; j < i; ++j)
            if (fields[i].member == fields[j].member) return false;
    return true;
}

// A typed pointer requires an accessible size_t data member. Its identity
// and byte offset are also retained for comparing concrete instantiations.
template<class Location>
struct Map {
    static constexpr unsigned version = 1;
#define CX_LOCATION_ENTRY(Member, Key) \
    {#Member, Key, sizeof(Key) - 1, offsetof(Location, Member), &Location::Member}
    inline static constexpr Entry<Location> fields[] = {
        CX_LOCATION_ENTRY(offset, "offset"),
        CX_LOCATION_ENTRY(line, "line"),
        CX_LOCATION_ENTRY(column, "column"),
    };
#undef CX_LOCATION_ENTRY
    static constexpr std::size_t count = sizeof(fields) / sizeof(fields[0]);
    static_assert(count == 3, "the CLI must project all three location fields");
    static_assert(unique_keys(fields), "duplicate or empty location JSON key");
    static_assert(unique_members(fields), "duplicate location member");

    template<class Emit>
    static void visit(const Location& value, Emit emit) {
        // Exact decomposition rejects an added member even when its type
        // would fit in an existing padding slot.
        [[maybe_unused]] const auto& [offset, line, column] = value;
        for (const auto& field : fields) emit(field.key, value.*field.member);
    }
};

} // namespace location_detail

template<class Location>
inline Json location(const Location& value) {
    Json result = Json::object();
    location_detail::Map<Location>::visit(value, [&](const char* key, std::size_t point) {
        result[key] = point;
    });
    return result;
}

} // namespace cx::capnp_cli_schema_projection
