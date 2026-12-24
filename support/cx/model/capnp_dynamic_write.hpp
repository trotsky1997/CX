// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "capnp_schema_layout.hpp"
#include "codec.hpp"
#include <algorithm>
#include <cmath>
#include <concepts>
#include <cstdint>
#include <expected>
#include <limits>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace cx::model::capnp::dynamic {

enum class ErrorCode {
    unknown_root, invalid_layout, unknown_field, duplicate_field, type_mismatch,
    out_of_range, unknown_enum, conflicting_union, unsupported_default,
    limit, wire_error, missing_field
};

struct Error {
    ErrorCode code;
    std::string path;
    std::string message;
    std::optional<impl::ErrorCode> wire_code{};
};
template<class T> using Result = std::expected<T, Error>;

struct Options {
    impl::Limits wire{};
    std::size_t preferred_segment_words = 1024;
    std::size_t max_values = 1000000;
    std::size_t max_depth = 64;
};

namespace detail {
// An owning, lossless representation of the JSON kinds used by the writer.
// Object entries retain their order and duplicates so they can be diagnosed.
struct Value {
    using Array = std::vector<Value>;
    using Object = std::vector<std::pair<std::string, Value>>;
    std::variant<std::nullptr_t, bool, std::int64_t, std::uint64_t, double,
                 std::string, Array, Object> data{nullptr};
};
struct ImportState {
    Options options;
    std::size_t count = 0;
    std::string path = "$";
};
template<class T> inline constexpr bool dependent_false = false;
template<class T> struct is_variant : std::false_type {};
template<class... T> struct is_variant<std::variant<T...>> : std::true_type {};
template<class T> concept Entry = requires(const T& x) { x.first; x.second; };
inline std::string member_path(std::string_view path, std::string_view key) {
    std::string out(path);
    out += "[\"";
    for (char c : key) {
        if (c == '\\' || c == '"') out += '\\';
        out += c;
    }
    out += "\"]";
    return out;
}
inline std::string index_path(std::string_view path, std::size_t index) {
    return std::string(path) + "[" + std::to_string(index) + "]";
}
template<class T> Result<Value> import_value(const T& input, ImportState& state,
                                             std::size_t depth);
template<class T> Result<Value> import_storage(const T& input, ImportState& state,
                                               std::size_t depth) {
    using U = std::remove_cvref_t<T>;
    if constexpr (is_variant<U>::value) {
        return std::visit([&](const auto& item) {
            return import_storage(item, state, depth);
        }, input);
    } else if constexpr (std::same_as<U, std::nullptr_t> || std::same_as<U, std::monostate>) {
        return Value{};
    } else if constexpr (std::same_as<U, bool>) {
        return Value{input};
    } else if constexpr (std::signed_integral<U>) {
        return Value{static_cast<std::int64_t>(input)};
    } else if constexpr (std::unsigned_integral<U>) {
        return Value{static_cast<std::uint64_t>(input)};
    } else if constexpr (std::floating_point<U>) {
        return Value{static_cast<double>(input)};
    } else if constexpr (std::convertible_to<const T&, std::string_view>) {
        return Value{std::string(std::string_view(input))};
    } else if constexpr (requires { input.begin(); input.end(); typename U::value_type; }) {
        using E = typename U::value_type;
        if constexpr (Entry<E>) {
            Value::Object out;
            for (const auto& entry : input) {
                if constexpr (std::convertible_to<decltype(entry.first), std::string_view>) {
                    std::string key(std::string_view(entry.first));
                    auto old = state.path;
                    state.path = member_path(old, key);
                    auto item = import_value(entry.second, state, depth + 1);
                    state.path = std::move(old);
                    if (!item) return std::unexpected(item.error());
                    out.emplace_back(std::move(key), std::move(*item));
                } else {
                    return std::unexpected(Error{ErrorCode::type_mismatch, state.path, "JSON object key must be a string"});
                }
            }
            return Value{std::move(out)};
        } else {
            Value::Array out;
            for (const auto& entry : input) {
                auto old = state.path;
                state.path = index_path(old, out.size());
                auto item = import_value(entry, state, depth + 1);
                state.path = std::move(old);
                if (!item) return std::unexpected(item.error());
                out.push_back(std::move(*item));
            }
            return Value{std::move(out)};
        }
    } else if constexpr (requires { input.data; }) {
        return import_storage(input.data, state, depth);
    } else if constexpr (requires { input.storage; }) {
        return import_storage(input.storage, state, depth);
    } else if constexpr (requires { input.value; }) {
        return import_storage(input.value, state, depth);
    } else if constexpr (requires { input.data(); } && !requires { input.begin(); }) {
        return import_storage(input.data(), state, depth);
    } else if constexpr (requires { input.storage(); }) {
        return import_storage(input.storage(), state, depth);
    } else if constexpr (std::derived_from<U, std::variant<std::nullptr_t>>) {
        return import_storage(static_cast<const std::variant<std::nullptr_t>&>(input), state, depth);
    } else {
        static_assert(dependent_false<U>, "Unsupported JSON value representation");
    }
}
template<class T> Result<Value> import_value(const T& input, ImportState& state,
                                             std::size_t depth) {
    if (depth > std::min(state.options.max_depth, state.options.wire.max_depth) ||
        state.count >= state.options.max_values)
        return std::unexpected(Error{ErrorCode::limit, state.path, "JSON value limit exceeded"});
    ++state.count;
    return import_storage(input, state, depth);
}
Result<::cx::Buffer> encode_value(const Value&, const schema::LayoutDocument&,
                                  std::string_view, Options);
} // namespace detail

// The result owns a complete ordinary (unpacked) Cap'n Proto message.
Result<::cx::Buffer> encode(const ::cx::json::value& object,
                           const schema::LayoutDocument& layout,
                           std::string_view root_name, Options options = {});
} // namespace cx::model::capnp::dynamic
