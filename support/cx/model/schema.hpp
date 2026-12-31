// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "codec.hpp"
#include <stdexcept>

namespace cx::model::impl {
// Paths are used only as JSON Pointers. No compiler-specific type names or
// memory addresses enter the output. First occurrences are readable inline.
struct schema_context {
    extra unknown;
    std::map<const void*, std::string> records;
};

template<class T> inline constexpr unsigned char type_tag{};

inline std::string pointer_component(std::string_view key) {
    // A $ref is a URI fragment containing a JSON Pointer. Escape JSON Pointer
    // separators first. Encode non-URI bytes using their UTF-8 representation.
    std::string token;
    constexpr std::string_view hex = "0123456789ABCDEF";
    for (std::size_t i = 0; i < key.size(); ++i) {
        auto c = static_cast<unsigned char>(key.at(i));
        if (c == '~') token += "~0";
        else if (c == '/') token += "~1";
        else if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                 (c >= '0' && c <= '9') || c == '-' || c == '.' || c == '_')
            token.push_back(static_cast<char>(c));
        else {
            token.push_back('%');
            token.push_back(hex[c >> 4]);
            token.push_back(hex[c & 15]);
        }
    }
    return token;
}

inline void lengths(object& obj, const rules& r, const char* min, const char* max) {
    if (r.shortest) obj.emplace(min, r.shortest.value());
    if (r.longest) obj.emplace(max, r.longest.value());
}

template<class T>
object make_schema(schema_context& context, const std::string& path, const rules& r = {}) {
    object obj;
    if constexpr (nullable<T>::value) {
        using U = inner<T>;
        static_assert(!nullable<U>::value, "Nested optional is ambiguous in JSON");
        obj["anyOf"] = array{make_schema<U>(context, path + "/anyOf/0", r),
                             object{{"type", "null"}}};
    } else if constexpr (variant_type<T>::value) {
        array branches;
        [&]<std::size_t... I>(std::index_sequence<I...>) {
            (branches.emplace_back(object{
                {"type", "object"},
                {"additionalProperties", context.unknown == extra::ignore},
                {"required", array{"index", "value"}},
                {"properties", object{
                    {"index", object{{"type", "integer"}, {"const", I}}},
                    {"value", make_schema<std::variant_alternative_t<I, T>>(
                        context, path + "/oneOf/" + std::to_string(I) + "/properties/value", r)}
                }}
            }), ...);
        }(std::make_index_sequence<std::variant_size_v<T>>{});
        obj["oneOf"] = std::move(branches);
    } else if constexpr (std::same_as<T, std::monostate>) {
        obj["type"] = "null";
    } else if constexpr (std::same_as<T,bool>) {
        obj["type"] = "boolean";
    } else if constexpr (std::same_as<T, std::byte>) {
        return make_schema<std::uint8_t>(context, path, r);
    } else if constexpr (std::same_as<T, std::chrono::year_month_day>
                         || std::same_as<T, std::chrono::sys_days>) {
        obj["type"] = "string";
        obj["format"] = "date";
        obj["minLength"] = 10;
        obj["maxLength"] = 10;
        obj["pattern"] = "^[0-9]{4}-[0-9]{2}-[0-9]{2}$";
    } else if constexpr (duration_type<T>::value) {
        obj = make_schema<typename T::rep>(context, path, r);
        obj["x-cx-duration-period"] = object{
            {"numerator", T::period::num}, {"denominator", T::period::den}};
    } else if constexpr (std::integral<T>) {
        static_assert(sizeof(T) <= 8);
        obj["type"] = "integer";
        auto lo = std::numeric_limits<T>::lowest(), hi = std::numeric_limits<T>::max();
        obj["minimum"] = r.minimum && compare_integer(lo, *r.minimum) < 0
                       ? value(*r.minimum) : value(lo);
        obj["maximum"] = r.maximum && compare_integer(hi, *r.maximum) > 0
                       ? value(*r.maximum) : value(hi);
    } else if constexpr (std::is_floating_point_v<T>) {
        static_assert(std::same_as<T,float> || std::same_as<T,double>);
        obj["type"] = "number";
        obj["minimum"] = r.minimum ? value(*r.minimum) : value(std::numeric_limits<T>::lowest());
        obj["maximum"] = r.maximum ? value(*r.maximum) : value(std::numeric_limits<T>::max());
    } else if constexpr (std::same_as<T, std::string> || std::same_as<T, std::u8string> || std::same_as<T, std::u16string> || std::same_as<T, std::u32string> || std::same_as<T, std::wstring>) {
        obj["type"] = "string";
        lengths(obj, r, "minLength", "maxLength");
    } else if constexpr (bitset_type<T>::value) {
        obj["type"] = "string";
        obj["minLength"] = bitset_type<T>::size;
        obj["maxLength"] = bitset_type<T>::size;
        // Reject any non-binary digit, without depending on end-anchor
        // behavior around a trailing newline.
        obj["not"] = object{{"pattern", "[^01]"}};
    } else if constexpr (complex_type<T>::value) {
        obj["type"] = "array";
        obj["items"] = make_schema<typename T::value_type>(context, path + "/items");
        obj["minItems"] = 2;
        obj["maxItems"] = 2;
    } else if constexpr (pair_type<T>::value) {
        obj["type"] = "array";
        obj["prefixItems"] = array{
            make_schema<typename T::first_type>(context, path + "/prefixItems/0"),
            make_schema<typename T::second_type>(context, path + "/prefixItems/1")};
        obj["items"] = false;
        obj["minItems"] = 2;
        obj["maxItems"] = 2;
    } else if constexpr (std::same_as<T, ::cx::Buffer>) {
        obj["type"] = "array";
        obj["items"] = make_schema<std::byte>(context, path + "/items");
        lengths(obj, r, "minItems", "maxItems");
    } else if constexpr (sequence<T>::value) {
        obj["type"] = "array";
        obj["items"] = make_schema<typename T::value_type>(context, path + "/items");
        if constexpr (sequence<T>::fixed) {
            obj["minItems"] = sequence<T>::size;
            obj["maxItems"] = sequence<T>::size;
        } else lengths(obj, r, "minItems", "maxItems");
    } else if constexpr (dictionary<T>::value) {
        obj["type"] = "object";
        obj["additionalProperties"] =
            make_schema<typename T::mapped_type>(context, path + "/additionalProperties");
        lengths(obj, r, "minProperties", "maxProperties");
    } else if constexpr (custom_leaf<T>) {
        obj = resolved_leaf_codec<T>::schema(r);
    } else {
        const auto [it, fresh] = context.records.emplace(&type_tag<T>, path);
        if (!fresh) return object{{"$ref", it->second}};
        obj["type"] = "object";
        obj["additionalProperties"] = context.unknown == extra::ignore;
        obj["required"] = array{};
        obj["properties"] = object{};
        std::optional<T> defaults;
        visit_fields<T>([&](const auto& d) {
            using U = member_type<T, std::remove_cvref_t<decltype(d)>>;
            auto name = std::string(d.spec.key);
            auto item = make_schema<U>(context, path + "/properties/" + pointer_component(name), d.spec);
            if (!d.spec.description.empty()) item["description"] = d.spec.description;
            if (d.spec.strict_type) item["x-cx-strict"] = true;
            if (d.spec.has_default) {
                if (!defaults) defaults.emplace();
                state s{};
                auto val = encode((*defaults).*d.member, s, d.spec);
                if (s.count)
                    throw std::domain_error("Invalid model default for " + name);
                item["default"] = std::move(val);
            } else obj.at("required").as<array>().emplace_back(name);
            obj.at("properties").as<object>().emplace(name, std::move(item));
        });
        if constexpr (requires(const T& x, issues& s) { T::cx_validate(x, s); } ||
                      requires(const T& x, issues& s) { cx_validate(x, s); })
            obj["x-cx-validator"] = true;
    }
    return obj;
}

// The schema describes the canonical wire form. Coercion, numerical
// representability and user predicates require the C++ validator.
template<class T>
value schema(options config = {}) {
    schema_context context{config.extra_fields, {}};
    value doc(make_schema<T>(context, "#"));
    doc.as<object>()["$schema"] = "https://json-schema.org/draft/2020-12/schema";
    return doc;
}

template<class T>
std::string schema_json(options config = {}) {
    return json::stringify(schema<T>(config));
}
} // namespace cx::model::impl
