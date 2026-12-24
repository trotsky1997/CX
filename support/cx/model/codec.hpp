// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "fields.hpp"

namespace cx::model::impl {
template<class T> struct variant_type : std::false_type {};
template<class... T>
struct variant_type<std::variant<T...>> : std::true_type {};

inline void check_length(state& s, std::size_t n, const rules& r, bool text) {
    if (r.shortest && n < *r.shortest)
        s.error(text ? "string_too_short" : "too_short",
                text ? "The string has too few characters" : "The collection has too few items");
    if (r.longest && n > *r.longest)
        s.error(text ? "string_too_long" : "too_long",
                text ? "The string has too many characters" : "The collection has too many items");
}

inline bool valid_text(state& s, std::string_view text, const rules& r = {}) {
    std::size_t points = 0;
    while (!text.empty()) {
        auto n = json::utf8(text);
        if (!n) {
            s.error("string_unicode", "Expected valid UTF-8");
            return false;
        }
        text.remove_prefix(n);
        ++points;
    }
    check_length(s, points, r, true);
    return true;
}

// Keep signed and unsigned integers exact even above 2^53.
template<class T>
constexpr int compare_integer(T value_, std::int64_t bound) {
    if constexpr (std::is_unsigned_v<T>) {
        if (bound < 0) return 1;
        auto b = static_cast<std::uint64_t>(bound);
        return value_ < b ? -1 : value_ > b;
    } else {
        return value_ < bound ? -1 : value_ > bound;
    }
}

template<class T>
constexpr int compare_bound(T n, std::int64_t bound) {
    if constexpr (std::is_floating_point_v<T>) {
        // Casting an out-of-range float to integer is undefined.
        if (n < -0x1p63) return -1;
        if (n >= 0x1p63) return 1;
        auto whole = static_cast<std::int64_t>(n);
        if (auto order = compare_integer(whole, bound)) return order;
        auto rest = n - static_cast<T>(whole);
        return rest < 0 ? -1 : rest > 0;
    } else {
        return compare_integer(n, bound);
    }
}

template<class T>
bool check_number(state& s, T n, const rules& r) {
    if constexpr (std::is_floating_point_v<T>) {
        if (!std::isfinite(n)) {
            s.error("finite_number", "Expected a finite JSON number");
            return false;
        }
    }
    if (r.minimum && compare_bound(n, *r.minimum) < 0)
        s.error("greater_than_equal", "The number is below the minimum");
    if (r.maximum && compare_bound(n, *r.maximum) > 0)
        s.error("less_than_equal", "The number is above the maximum");
    return true;
}

template<class T, class N>
bool assign_integer(T& out, N number, state& s) {
    static_assert(sizeof(T) <= sizeof(std::uint64_t), "Only JSON integers up to 64 bits are supported");
    if constexpr (std::is_signed_v<T>) {
        if (compare_integer(number, std::numeric_limits<T>::lowest()) < 0 ||
            compare_integer(number, std::numeric_limits<T>::max()) > 0) {
            s.error("int_range", "Integer is outside the destination type's range");
            return false;
        }
    } else {
        if (compare_integer(number, 0) < 0 ||
            static_cast<std::uint64_t>(number) > std::numeric_limits<T>::max()) {
            s.error("int_range", "Integer is outside the unsigned destination type's range");
            return false;
        }
    }
    out = static_cast<T>(number);
    return true;
}

template<class T>
bool read_integer(const value& v, T& out, state& s) {
    if (v.is<std::int64_t>()) return assign_integer(out, v.as<std::int64_t>(), s);
    if (v.is<std::uint64_t>()) return assign_integer(out, v.as<std::uint64_t>(), s);
    s.error("int_type", "Expected an integer without a decimal point or exponent");
    return false;
}

template<class T>
bool read_float(const value& v, T& out, state& s) {
    static_assert(std::same_as<T,float> || std::same_as<T,double>,
                  "JSON floating fields must be float or double");
    double n;
    if (v.is<double>()) n = v.as<double>();
    else if (v.is<std::int64_t>()) n = static_cast<double>(v.as<std::int64_t>());
    else if (v.is<std::uint64_t>()) n = static_cast<double>(v.as<std::uint64_t>());
    else {
        s.error("float_type", "Expected a number");
        return false;
    }
    if (!std::isfinite(n) || std::abs(n) > std::numeric_limits<T>::max()) {
        s.error("float_range", "Number is outside the finite destination range");
        return false;
    }
    out = static_cast<T>(n);
    if (n != 0 && out == 0) {
        s.error("float_range", "Number would underflow to zero");
        return false;
    }
    return true;
}

template<class T>
void decode_number(const value& v, T& out, state& s, const rules& r, bool coerce) {
    if (coerce && v.is<std::string>()) {
        auto text = std::string_view(v.string());
        // Only decimal JSON numbers are admitted.
        if (!text.empty() && text.size() <= 128 &&
            (text[0] == '-' || (text[0] >= '0' && text[0] <= '9')) &&
            text.find_first_of(" \t\r\n") == std::string_view::npos) {
            auto number = json::parse(text);
            if (number) {
                decode_number(*number, out, s, r, false);
                return;
            }
        }
        if constexpr (std::integral<T>) s.error("int_parsing", "Expected decimal integer text");
        else s.error("float_parsing", "Expected decimal number text");
        return;
    }
    if constexpr (std::integral<T>) {
        if (!read_integer(v, out, s)) return;
    } else {
        if (!read_float(v, out, s)) return;
    }
    check_number(s, out, r);
}

template<class T>
void validate_record(const T& row, state& s, std::size_t before) {
    if (s.count != before) return;
    issues report(s);
    if constexpr (requires { T::cx_validate(row, report); }) {
        static_assert(std::same_as<void, decltype(T::cx_validate(row, report))>,
                      "Record validators must return void and report issues explicitly");
        T::cx_validate(row, report);
    } else if constexpr (requires { cx_validate(row, report); }) {
        static_assert(std::same_as<void, decltype(cx_validate(row, report))>);
        cx_validate(row, report);
    }
}

template<class T>
value encode(const T& data, state& s, const rules& r = {});

template<class T>
void decode(const value& v, T& out, state& s, const rules& r = {}) {
    if (s.failure.truncated || !s.depth()) return;
    const bool coerce = !r.strict_type && s.config.types == typing::coerce;
    if constexpr (nullable<T>::value) {
        static_assert(!nullable<inner<T>>::value, "Nested optional is ambiguous in JSON");
        if (v.is<std::nullptr_t>()) out.reset();
        else decode(v, out.emplace(), s, r);
    } else if constexpr (variant_type<T>::value) {
        if (!v.is<object>()) {
            s.error("variant_type", "Expected a tagged variant object");
            return;
        }
        const auto& input = v.as<object>();
        if (!s.items(input.size())) return;
        std::size_t index = 0;
        bool valid_index = false;
        {
            scope at(s, "index");
            if (!s.depth()) return;
            auto pos = input.find("index");
            if (pos == input.end()) s.error("missing", "Required field is missing");
            else if (read_integer(pos->second, index, s)) {
                if (index >= std::variant_size_v<T>)
                    s.error("variant_index", "Variant index is outside the alternative range");
                else valid_index = true;
            }
        }
        auto pos = input.find("value");
        {
            scope at(s, "value");
            if (!s.depth()) return;
            if (pos == input.end()) s.error("missing", "Required field is missing");
            else if (valid_index && !s.failure.truncated) {
                [&]<std::size_t... I>(std::index_sequence<I...>) {
                    ((index == I ? (decode(pos->second, out.template emplace<I>(), s, r), true)
                                 : false) || ...);
                }(std::make_index_sequence<std::variant_size_v<T>>{});
            }
        }
        if (s.config.extra_fields == extra::forbid) {
            for (const auto& entry : input) {
                if (s.failure.truncated) break;
                if (entry.first != "index" && entry.first != "value" && valid_text(s, entry.first)) {
                    scope at(s, entry.first);
                    s.error("extra_forbidden", "Unexpected field");
                }
            }
        }
    } else if constexpr (std::same_as<T, std::monostate>) {
        if (!v.is<std::nullptr_t>()) s.error("null_type", "Expected null");
    } else if constexpr (std::same_as<T, bool>) {
        if (v.is<bool>()) out = v.as<bool>();
        else if (coerce && v.is<std::string>() && (v.string()=="true" || v.string()=="false"))
            out = v.string()=="true";
        else s.error("bool_type", "Expected true or false");
    } else if constexpr (numeric<T>) {
        decode_number(v, out, s, r, coerce);
    } else if constexpr (std::same_as<T, std::string>) {
        if (!v.is<std::string>()) s.error("string_type", "Expected a string");
        else if (valid_text(s, v.string(), r)) out = v.string();
    } else if constexpr (sequence<T>::value) {
        if (!v.is<array>()) {
            s.error("list_type", "Expected an array");
            return;
        }
        const auto& items = v.as<array>();
        if (!s.items(items.size())) return;
        check_length(s, items.size(), r, false);
        if constexpr (sequence<T>::fixed) {
            if (items.size() != sequence<T>::size) {
                s.error("array_size", "Expected the exact number of array elements");
                return;
            }
        } else {
            out.clear();
            out.reserve(items.size());
        }
        for (std::size_t i=0; i<items.size() && !s.failure.truncated; ++i) {
            scope at(s, i);
            typename T::value_type item{};
            auto before = s.count;
            decode(items[i], item, s);
            if (s.count == before) {
                if constexpr (sequence<T>::fixed) out[i] = std::move(item);
                else out.push_back(std::move(item));
            }
        }
    } else if constexpr (dictionary<T>::value) {
        if (!v.is<object>()) {
            s.error("dict_type", "Expected an object of named values");
            return;
        }
        const auto& input = v.as<object>();
        if (!s.items(input.size())) return;
        check_length(s, input.size(), r, false);
        out.clear();
        for (const auto& [name, item] : input) {
            if (s.failure.truncated) break;
            if (!valid_text(s, name)) continue;
            scope at(s, name);
            auto [p, inserted] = out.try_emplace(name);
            if (!inserted) s.error("key_collision", "Distinct keys compare equal in this map");
            else decode(item, p->second, s);
        }
    } else if constexpr (custom_leaf<T>) {
        leaf_context ctx(s);
        resolved_leaf_codec<T>::decode(v, out, ctx, r);
    } else {
        if (!v.is<object>()) {
            s.error("model_type", "Expected an object with named fields");
            return;
        }
        auto before = s.count;
        const auto& input = v.as<object>();
        if (!s.items(input.size())) return;
        visit_fields<T>([&](const auto& d) {
            if (s.failure.truncated) return;
            scope at(s, d.spec.key);
            auto pos = input.find(d.spec.key);
            if (pos != input.end()) decode(pos->second, out.*d.member, s, d.spec);
            else if (!d.spec.has_default) s.error("missing", "Required field is missing");
            else (void)encode(out.*d.member, s, d.spec);
        });
        if (s.config.extra_fields == extra::forbid) {
            for (const auto& entry : input) {
                if (s.failure.truncated) break;
                bool found = false;
                visit_fields<T>([&](const auto& d) { found |= (d.spec.key == entry.first); });
                if (!found && valid_text(s, entry.first)) {
                    scope at(s, entry.first);
                    s.error("extra_forbidden", "Unexpected field");
                }
            }
        }
        validate_record(out, s, before);
    }
}

template<class T>
value encode(const T& data, state& s, const rules& r) {
    if (s.failure.truncated || !s.depth()) return nullptr;
    if constexpr (nullable<T>::value) {
        static_assert(!nullable<inner<T>>::value, "Nested optional is ambiguous in JSON");
        return data ? encode(*data, s, r) : value(nullptr);
    } else if constexpr (variant_type<T>::value) {
        if (data.valueless_by_exception()) {
            s.error("variant_valueless", "Cannot encode a valueless variant");
            return nullptr;
        }
        if (!s.items(2)) return nullptr;
        value encoded(object{});
        auto& tagged = encoded.as<object>();
        {
            scope at(s, "index");
            if (!s.depth()) return nullptr;
            tagged.emplace("index", data.index());
        }
        {
            scope at(s, "value");
            [&]<std::size_t... I>(std::index_sequence<I...>) {
                ((data.index() == I ? (tagged.emplace("value", encode(std::get<I>(data), s, r)), true)
                                    : false) || ...);
            }(std::make_index_sequence<std::variant_size_v<T>>{});
        }
        return encoded;
    } else if constexpr (std::same_as<T, std::monostate>) {
        return nullptr;
    } else if constexpr (std::same_as<T, bool>) {
        return data;
    } else if constexpr (numeric<T>) {
        static_assert(sizeof(T) <= 8, "Number type is wider than the JSON implementation");
        if (!check_number(s, data, r)) return nullptr;
        if constexpr (std::is_floating_point_v<T>) return static_cast<double>(data);
        else return data;
    } else if constexpr (std::same_as<T, std::string>) {
        if (!valid_text(s, data, r)) return nullptr;
        return data;
    } else if constexpr (sequence<T>::value) {
        if (!s.items(data.size())) return nullptr;
        check_length(s, data.size(), r, false);
        value encoded(array{});
        auto& result_ = encoded.as<array>();
        result_.reserve(data.size());
        for (std::size_t i=0; i<data.size() && !s.failure.truncated; ++i) {
            scope at(s, i);
            result_.push_back(encode(data[i], s));
        }
        return encoded;
    } else if constexpr (dictionary<T>::value) {
        if (!s.items(data.size())) return nullptr;
        check_length(s, data.size(), r, false);
        value encoded(object{});
        auto& result_ = encoded.as<object>();
        for (const auto& [name, item] : data) {
            if (s.failure.truncated) break;
            if (!valid_text(s, name)) continue;
            scope at(s, name);
            result_.emplace(name, encode(item, s));
        }
        return encoded;
    } else if constexpr (custom_leaf<T>) {
        leaf_context ctx(s);
        return resolved_leaf_codec<T>::encode(data, ctx, r);
    } else {
        std::size_t before = s.count;
        value encoded(object{});
        auto& record = encoded.as<object>();
        visit_fields<T>([&](const auto& d) {
            if (s.failure.truncated) return;
            scope at(s, d.spec.key);
            record.emplace(d.spec.key, encode(data.*d.member, s, d.spec));
        });
        if (s.items(record.size())) validate_record(data, s, before);
        return encoded;
    }
}

template<class T>
result<T> validate(const value& input, options config = {}) {
    T result_{};
    state s{config};
    decode(input, result_, s);
    if (s.count) return std::unexpected(std::move(s.failure));
    return result_;
}

template<class T>
result<T> validate_json(std::string_view bytes, options config = {}) {
    state s{config};
    if (bytes.size() > config.max_bytes) {
        s.error("input_too_large", "The JSON input exceeds the configured byte limit");
    } else {
        auto raw = json::parse(bytes);
        if (raw) return validate<T>(*raw, config);
        s.error("json_invalid", raw.error().message, raw.error().offset);
    }
    return std::unexpected(std::move(s.failure));
}

template<class T>
result<value> dump(const T& data, options config = {}) {
    state s{config};
    auto encoded = encode(data, s);
    if (s.count) return std::unexpected(std::move(s.failure));
    return encoded;
}

template<class T>
result<std::string> dump_json(const T& data, options config = {}) {
    auto v = dump(data, config);
    if (!v) return std::unexpected(std::move(v.error()));
    auto text = json::stringify(*v);
    if (text.size() > config.max_bytes) {
        state s{config};
        s.error("output_too_large", "Serialized JSON exceeds the configured byte limit");
        return std::unexpected(std::move(s.failure));
    }
    return text;
}

} // namespace cx::model::impl
