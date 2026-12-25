// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "fields.hpp"

namespace cx::model::impl {
template<class T> struct variant_type : std::false_type {};
template<class... T>
struct variant_type<std::variant<T...>> : std::true_type {};
template<class T> struct bitset_type : std::false_type {};
template<std::size_t N> struct bitset_type<std::bitset<N>> : std::true_type {
    static constexpr std::size_t size = N;
};
template<class T> struct pair_type : std::false_type {};
template<class A, class B> struct pair_type<std::pair<A, B>> : std::true_type {};
template<class T> struct complex_type : std::false_type {};
template<class T> struct complex_type<std::complex<T>>
    : std::bool_constant<std::same_as<T, float> || std::same_as<T, double>> {};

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
    const std::size_t bytes = text.size();
    while (!text.empty()) {
        auto n = json::utf8(text);
        if (!n) {
            s.error("string_unicode", "Expected valid UTF-8", bytes - text.size());
            return false;
        }
        text.remove_prefix(n);
        ++points;
    }
    check_length(s, points, r, true);
    return true;
}

// The caller validates UTF-8 before converting its scalar sequences.
inline unsigned consume_valid_utf8_scalar(std::string_view& text) {
    const auto length = json::utf8(text);
    const auto lead = static_cast<unsigned char>(text.front());
    unsigned scalar = length == 1 ? lead : (lead & (0x7fu >> length));
    for (std::size_t i = 1; i < length; ++i)
        scalar = (scalar << 6) | (static_cast<unsigned char>(text[i]) & 0x3fu);
    text.remove_prefix(length);
    return scalar;
}

inline std::u16string utf16_from_valid_utf8(std::string_view text) {
    std::u16string result;
    result.reserve(text.size());
    while (!text.empty()) {
        auto scalar = consume_valid_utf8_scalar(text);
        if (scalar <= 0xffffu) result.push_back(static_cast<char16_t>(scalar));
        else {
            scalar -= 0x10000u;
            result.push_back(static_cast<char16_t>(0xd800u + (scalar >> 10)));
            result.push_back(static_cast<char16_t>(0xdc00u + (scalar & 0x3ffu)));
        }
    }
    return result;
}

inline std::u32string utf32_from_valid_utf8(std::string_view text) {
    std::u32string result;
    result.reserve(text.size());
    while (!text.empty())
        result.push_back(static_cast<char32_t>(consume_valid_utf8_scalar(text)));
    return result;
}

inline value encode_utf32(std::u32string_view data, state& s, const rules& r) {
    std::string text;
    for (std::size_t i = 0; i < data.size(); ++i) {
        const auto scalar = data[i];
        if (scalar > 0x10ffffu || (scalar >= 0xd800u && scalar <= 0xdfffu)) {
            s.error("string_unicode", "Expected a Unicode scalar value", i);
            return nullptr;
        }
        json::append_utf8(text, static_cast<unsigned>(scalar));
    }
    check_length(s, data.size(), r, true);
    return value(std::move(text));
}

inline value encode_utf16(std::u16string_view data, state& s, const rules& r) {
    std::string text;
    std::size_t points = 0;
    for (std::size_t i = 0; i < data.size(); ++i, ++points) {
        unsigned scalar = data[i];
        if (scalar >= 0xd800u && scalar <= 0xdbffu) {
            if (i + 1 >= data.size() || data[i + 1] < 0xdc00u || data[i + 1] > 0xdfffu) {
                s.error("string_unicode", "Expected a UTF-16 surrogate pair", i);
                return nullptr;
            }
            scalar = 0x10000u + ((scalar - 0xd800u) << 10) + (data[++i] - 0xdc00u);
        } else if (scalar >= 0xdc00u && scalar <= 0xdfffu) {
            s.error("string_unicode", "Unexpected UTF-16 low surrogate", i);
            return nullptr;
        }
        json::append_utf8(text, scalar);
    }
    check_length(s, points, r, true);
    return value(std::move(text));
}

// Native wide strings on supported platforms use UTF-16 (16-bit wchar_t)
// or UTF-32 (32-bit wchar_t), independently of the process locale.
inline std::wstring wide_from_valid_utf8(std::string_view text) {
    static_assert(sizeof(wchar_t) == 2 || sizeof(wchar_t) == 4,
                  "Model wide strings require 16-bit or 32-bit wchar_t");
    if constexpr (sizeof(wchar_t) == 2) {
        auto units = utf16_from_valid_utf8(text);
        return {units.begin(), units.end()};
    } else {
        auto units = utf32_from_valid_utf8(text);
        return {units.begin(), units.end()};
    }
}

inline value encode_wide(std::wstring_view data, state& s, const rules& r) {
    if constexpr (sizeof(wchar_t) == 2) {
        std::u16string units(data.begin(), data.end());
        return encode_utf16(units, s, r);
    } else {
        std::u32string units(data.begin(), data.end());
        return encode_utf32(units, s, r);
    }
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

inline void decode_calendar_date(const value& v, std::chrono::year_month_day& out, state& s) {
    if (!v.is<std::string>()) {
        s.error("string_type", "Expected a calendar date string");
        return;
    }
    const auto& text = v.string();
    if (text.size() != 10 || text[4] != '-' || text[7] != '-') {
        s.error("date_format", "Expected YYYY-MM-DD");
        return;
    }
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (i != 4 && i != 7 && (text[i] < '0' || text[i] > '9')) {
            s.error("date_format", "Expected an ASCII date digit", i);
            return;
        }
    }
    auto digits = [&](std::size_t start, std::size_t length) {
        unsigned result = 0;
        for (std::size_t i = start; i < start + length; ++i)
            result = result * 10 + static_cast<unsigned>(text[i] - '0');
        return result;
    };
    const auto year = digits(0,4);
    const auto date = std::chrono::year(static_cast<int>(year)) /
                      std::chrono::month(digits(5,2)) /
                      std::chrono::day(digits(8,2));
    if (year == 0 || !date.ok()) {
        s.error("date_range", "Expected a valid calendar date in years 0001 through 9999");
        return;
    }
    out = date;
}

inline value encode_calendar_date(std::chrono::year_month_day date, state& s) {
    const auto year = static_cast<int>(date.year());
    if (year < 1 || year > 9999 || !date.ok()) {
        s.error("date_range", "Expected a valid calendar date in years 0001 through 9999");
        return nullptr;
    }
    std::string text("0000-00-00");
    auto digits = [&](unsigned number, std::size_t start, std::size_t length) {
        while (length) {
            text[start + --length] = static_cast<char>('0' + number % 10);
            number /= 10;
        }
    };
    digits(static_cast<unsigned>(year), 0, 4);
    digits(static_cast<unsigned>(date.month()), 5, 2);
    digits(static_cast<unsigned>(date.day()), 8, 2);
    return value(std::move(text));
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
    } else if constexpr (std::same_as<T, std::byte>) {
        std::uint8_t octet{};
        const auto before = s.count;
        decode_number(v, octet, s, r, coerce);
        if (s.count == before) out = static_cast<std::byte>(octet);
    } else if constexpr (std::same_as<T, std::chrono::sys_days>) {
        std::chrono::year_month_day date{};
        const auto before = s.count;
        decode_calendar_date(v, date, s);
        if (s.count == before) out = std::chrono::sys_days(date);
    } else if constexpr (std::same_as<T, std::chrono::year_month_day>) {
        decode_calendar_date(v, out, s);
    } else if constexpr (duration_type<T>::value) {
        typename T::rep count{};
        const auto before = s.count;
        decode_number(v, count, s, r, coerce);
        if (s.count == before) out = T(count);
    } else if constexpr (numeric<T>) {
        decode_number(v, out, s, r, coerce);
    } else if constexpr (std::same_as<T, std::wstring>) {
        if (!v.is<std::string>()) s.error("string_type", "Expected a string");
        else if (valid_text(s, v.string(), r))
            out = wide_from_valid_utf8(v.string());
    } else if constexpr (std::same_as<T, std::u32string>) {
        if (!v.is<std::string>()) s.error("string_type", "Expected a string");
        else if (valid_text(s, v.string(), r))
            out = utf32_from_valid_utf8(v.string());
    } else if constexpr (std::same_as<T, std::u16string>) {
        if (!v.is<std::string>()) s.error("string_type", "Expected a string");
        else if (valid_text(s, v.string(), r))
            out = utf16_from_valid_utf8(v.string());
    } else if constexpr (std::same_as<T, std::u8string>) {
        if (!v.is<std::string>()) s.error("string_type", "Expected a string");
        else if (valid_text(s, v.string(), r)) {
            out.clear();
            out.reserve(v.string().size());
            for (unsigned char unit : v.string())
                out.push_back(static_cast<char8_t>(unit));
        }
    } else if constexpr (std::same_as<T, std::string>) {
        if (!v.is<std::string>()) s.error("string_type", "Expected a string");
        else if (valid_text(s, v.string(), r)) out = v.string();
    } else if constexpr (bitset_type<T>::value) {
        if (!v.is<std::string>()) {
            s.error("string_type", "Expected a binary bitset string");
            return;
        }
        const auto& text = v.string();
        constexpr auto size = bitset_type<T>::size;
        if (text.size() != size) {
            s.error("bitset_size", "Expected exactly the declared number of binary digits");
            return;
        }
        T converted{};
        for (std::size_t i = 0; i < size; ++i) {
            if (text[i] != '0' && text[i] != '1') {
                s.error("bitset_digit", "Expected a binary digit", i);
                return;
            }
            if (text[i] == '1') converted.set(size - 1 - i);
        }
        out = converted;
    } else if constexpr (complex_type<T>::value) {
        if (!v.is<array>()) {
            s.error("list_type", "Expected a complex number array [real, imaginary]");
            return;
        }
        const auto& items = v.as<array>();
        if (!s.items(items.size())) return;
        if (items.size() != 2) {
            s.error("array_size", "Expected exactly two complex number components");
            return;
        }
        typename T::value_type real{}, imaginary{};
        const auto before = s.count;
        {
            scope at(s, std::size_t{0});
            decode(items[0], real, s);
        }
        {
            scope at(s, std::size_t{1});
            decode(items[1], imaginary, s);
        }
        if (s.count == before) out = T(real, imaginary);
    } else if constexpr (pair_type<T>::value) {
        if (!v.is<array>()) {
            s.error("list_type", "Expected a pair array");
            return;
        }
        const auto& items = v.as<array>();
        if (!s.items(items.size())) return;
        if (items.size() != 2) {
            s.error("array_size", "Expected exactly two pair elements");
            return;
        }
        {
            scope at(s, std::size_t{0});
            decode(items[0], out.first, s);
        }
        {
            scope at(s, std::size_t{1});
            decode(items[1], out.second, s);
        }
    } else if constexpr (std::same_as<T, ::cx::Buffer>) {
        if (!v.is<array>()) {
            s.error("list_type", "Expected an array of octets");
            return;
        }
        const auto& items=v.as<array>();
        if(!s.items(items.size()))return;
        const auto initial=s.count;
        check_length(s,items.size(),r,false);
        if(s.count!=initial)return;
        auto buffer=::cx::Buffer::with_size(items.size());
        for(std::size_t i=0;i<items.size() && !s.failure.truncated;++i) {
            scope at(s,i);
            std::uint8_t octet{};
            auto before=s.count;
            decode_number(items[i],octet,s,{},false);
            if(s.count==before)buffer.bytes()[i]=static_cast<std::byte>(octet);
        }
        if(s.count==initial)out=std::move(buffer);
    } else if constexpr (sequence<T>::value) {
        if (!v.is<array>()) {
            s.error("list_type", "Expected an array");
            return;
        }
        const auto& items = v.as<array>();
        if (!s.items(items.size())) return;
        check_length(s, items.size(), r, false);
        if constexpr (requires { out.before_begin(); }) {
            out.clear();
            auto tail = out.before_begin();
            for (std::size_t i=0; i<items.size() && !s.failure.truncated; ++i) {
                scope at(s, i);
                typename T::value_type item{};
                auto before = s.count;
                decode(items[i], item, s);
                if (s.count == before)
                    tail = out.insert_after(tail, std::move(item));
            }
        } else {
            if constexpr (sequence<T>::fixed) {
                if (items.size() != sequence<T>::size) {
                    s.error("array_size", "Expected the exact number of array elements");
                    return;
                }
            } else {
                out.clear();
                if constexpr (requires { out.reserve(items.size()); })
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
            auto [p, inserted] = [&] {
                if constexpr (std::same_as<typename T::key_type, std::u8string>) {
                    std::u8string key;
                    key.reserve(name.size());
                    for (unsigned char unit : name)
                        key.push_back(static_cast<char8_t>(unit));
                    return out.try_emplace(std::move(key));
                } else return out.try_emplace(name);
            }();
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
    } else if constexpr (std::same_as<T, std::byte>) {
        auto octet = std::to_integer<std::uint8_t>(data);
        if (!check_number(s, octet, r)) return nullptr;
        return value(octet);
    } else if constexpr (std::same_as<T, std::chrono::sys_days>) {
        using namespace std::chrono;
        const auto minimum = sys_days{year(1)/month(1)/day(1)};
        const auto maximum = sys_days{year(9999)/month(12)/day(31)};
        // Avoid constructing a calendar date from an unrepresentable day count.
        if (data < minimum || data > maximum) {
            s.error("date_range", "Expected a valid calendar date in years 0001 through 9999");
            return nullptr;
        }
        return encode_calendar_date(year_month_day(data), s);
    } else if constexpr (std::same_as<T, std::chrono::year_month_day>) {
        return encode_calendar_date(data, s);
    } else if constexpr (duration_type<T>::value) {
        return encode(data.count(), s, r);
    } else if constexpr (numeric<T>) {
        static_assert(sizeof(T) <= 8, "Number type is wider than the JSON implementation");
        if (!check_number(s, data, r)) return nullptr;
        if constexpr (std::is_floating_point_v<T>) return static_cast<double>(data);
        else return data;
    } else if constexpr (std::same_as<T, std::wstring>) {
        return encode_wide(data, s, r);
    } else if constexpr (std::same_as<T, std::u32string>) {
        return encode_utf32(data, s, r);
    } else if constexpr (std::same_as<T, std::u16string>) {
        return encode_utf16(data, s, r);
    } else if constexpr (std::same_as<T, std::u8string>) {
        const std::string_view text(reinterpret_cast<const char*>(data.data()), data.size());
        if (!valid_text(s, text, r)) return nullptr;
        return value(text);
    } else if constexpr (std::same_as<T, std::string>) {
        if (!valid_text(s, data, r)) return nullptr;
        return data;
    } else if constexpr (bitset_type<T>::value) {
        return value(data.to_string());
    } else if constexpr (complex_type<T>::value) {
        if (!s.items(2)) return nullptr;
        array entries;
        {
            scope at(s, std::size_t{0});
            entries.push_back(encode(data.real(), s));
        }
        {
            scope at(s, std::size_t{1});
            entries.push_back(encode(data.imag(), s));
        }
        return value(std::move(entries));
    } else if constexpr (pair_type<T>::value) {
        if (!s.items(2)) return nullptr;
        array entries;
        {
            scope at(s, std::size_t{0});
            entries.push_back(encode(data.first, s));
        }
        {
            scope at(s, std::size_t{1});
            entries.push_back(encode(data.second, s));
        }
        return value(std::move(entries));
    } else if constexpr (std::same_as<T, ::cx::Buffer>) {
        if(!s.items(data.size()))return nullptr;
        check_length(s,data.size(),r,false);
        value encoded(array{});
        auto& result_=encoded.as<array>();
        result_.reserve(data.size());
        std::size_t index=0;
        for(auto octet:data.bytes()) {
            if(s.failure.truncated)break;
            scope at(s,index++);
            result_.push_back(encode(octet,s));
        }
        return encoded;
    } else if constexpr (sequence<T>::value) {
        std::size_t count = 0;
        if constexpr (requires { data.size(); }) {
            count = data.size();
        } else {
            for (const auto& item : data) {
                (void)item;
                if (count == s.config.max_items) {
                    s.error("collection_limit", "The collection exceeds the configured size limit");
                    return nullptr;
                }
                ++count;
            }
        }
        if (!s.items(count)) return nullptr;
        check_length(s, count, r, false);
        value encoded(array{});
        auto& result_ = encoded.as<array>();
        result_.reserve(count);
        std::size_t index = 0;
        for (const auto& item : data) {
            if (s.failure.truncated) break;
            scope at(s, index++);
            result_.push_back(encode(item, s));
        }
        return encoded;
    } else if constexpr (dictionary<T>::value) {
        if (!s.items(data.size())) return nullptr;
        check_length(s, data.size(), r, false);
        value encoded(object{});
        auto& result_ = encoded.as<object>();
        for (const auto& [name, item] : data) {
            if (s.failure.truncated) break;
            const std::string_view key = [&]() -> std::string_view {
                if constexpr (std::same_as<typename T::key_type, std::u8string>)
                    return {reinterpret_cast<const char*>(name.data()), name.size()};
                else return name;
            }();
            if (!valid_text(s, key)) continue;
            scope at(s, key);
            result_.emplace(std::string(key), encode(item, s));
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
        auto raw = json::parse(bytes,{config.max_depth,config.max_items});
        if (raw) return validate<T>(*raw, config);
        auto& cause=raw.error();
        s.path.assign(cause.reversed_path.rbegin(),cause.reversed_path.rend());
        const auto code=cause.kind==json::parse_error_kind::depth_limit ? "recursion_limit" :
                        cause.kind==json::parse_error_kind::item_limit ? "collection_limit" : "json_invalid";
        s.error(code, cause.message, cause.offset);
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
