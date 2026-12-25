// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cx/json.hpp>
#include <cx/core/buffer.hpp>

#include <algorithm>
#include <array>
#include <bitset>
#include <charconv>
#include <chrono>
#include <cmath>
#include <complex>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <expected>
#include <forward_list>
#include <limits>
#include <list>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

#if defined(__cpp_impl_reflection) && defined(__cpp_expansion_statements) && __has_include(<meta>)
#include <meta>
#define CX_MODEL_REFLECTION 1
#endif

namespace cx::model::impl {
namespace json = ::cx::json::impl;
using json::array;
using json::object;
using json::value;

enum class extra { forbid, ignore };
enum class typing { strict, coerce };

struct options {
    typing types = typing::strict;
    extra extra_fields = extra::forbid;
    std::size_t max_bytes = 8 * 1024 * 1024;
    std::size_t max_errors = 64;
    std::size_t max_items = 100000;
    std::size_t max_depth = 64;
};

using path_segment = std::variant<std::string, std::size_t>;
using location = std::vector<path_segment>;

struct wire_position {
    std::uint32_t segment = 0;
    std::uint64_t word = 0;
};

struct issue {
    std::string type;
    location loc;
    std::string msg;
    std::optional<std::size_t> offset;
    std::optional<wire_position> wire;
};

struct validation_error {
    std::vector<issue> errors;
    bool truncated = false;

    // Error paths and codes are stable. Never copy the offending input into a message.
    value as_value() const {
        array all;
        for (const auto& e : errors) {
            array path;
            for (const auto& segment : e.loc)
                std::visit([&](const auto& item) { path.emplace_back(item); }, segment);
            object item{{"type", e.type}, {"loc", std::move(path)}, {"msg", e.msg}};
            if (e.offset) item["offset"] = *e.offset;
            if (e.wire) item["wire"] = object{{"segment", e.wire->segment}, {"word", e.wire->word}};
            all.emplace_back(std::move(item));
        }
        return object{{"format", "cx.model.errors/1"}, {"errors", std::move(all)},
                      {"truncated", truncated}};
    }

    std::string json() const { return ::cx::json::impl::stringify(as_value()); }
};

template<class T>
using result = std::expected<T, validation_error>;

struct state {
    options config;
    validation_error failure{};
    location path{};
    std::size_t count = 0;

    void error(std::string_view code, std::string_view reason,
               std::optional<std::size_t> offset = {},
               std::optional<wire_position> wire = {}) {
        ++count;
        if (failure.errors.size() < std::max<std::size_t>(1, config.max_errors))
            failure.errors.push_back({std::string(code), path, std::string(reason), offset, wire});
        else
            failure.truncated = true;
    }

    bool depth() {
        if (path.size() <= std::min<std::size_t>(config.max_depth, 128)) return true;
        error("recursion_limit", "The model nesting limit was exceeded");
        return false;
    }

    bool items(std::size_t size) {
        if (size <= config.max_items) return true;
        error("collection_limit", "The collection exceeds the configured size limit");
        return false;
    }
};

class scope {
    state& ctx;
public:
    scope(state& s, std::string_view name) : ctx(s) { ctx.path.emplace_back(std::string(name)); }
    scope(state& s, std::size_t index) : ctx(s) { ctx.path.emplace_back(index); }
    scope(const scope&) = delete;
    scope& operator=(const scope&) = delete;
    ~scope() { ctx.path.pop_back(); }
};

// Custom validators run only after all fields of a record have validated.
class issues {
    state& ctx;
public:
    explicit issues(state& s) : ctx(s) {}
    issues(const issues&) = delete;
    void add(std::string_view code, std::string_view message) {
        ctx.error(code, message);
    }
    void add(std::string_view field_name, std::string_view code, std::string_view message) {
        scope field_scope(ctx, field_name);
        ctx.error(code, message);
    }
    // Paths are relative to the current record. Restore the original path
    // even when reporting allocates or throws.
    void add_at(const location& relative, std::string_view code, std::string_view message) {
        struct restore_path {
            location& path;
            std::size_t original;
            ~restore_path() { path.resize(original); }
        } restore{ctx.path, ctx.path.size()};
        ctx.path.insert(ctx.path.end(), relative.begin(), relative.end());
        ctx.error(code, message);
    }
};

// A structural annotation owns its text, so a literal can be used in C++26 metadata.
struct alias {
    std::array<char, 96> name{};
    template<std::size_t N>
    consteval alias(const char (&s)[N]) {
        static_assert(N > 1 && N <= 96, "Model aliases must contain 1 to 95 UTF-8 bytes");
        auto text = std::string_view(s, N - 1);
        for (std::size_t i = 0; i < N - 1; ++i) {
            if (!text.at(i)) throw "A model alias must not contain a null byte";
            name.at(i) = text.at(i);
        }
    }
};
struct bounds { std::int64_t minimum, maximum; };
struct length { std::size_t minimum, maximum; };
struct default_marker {};
struct strict_marker {};
inline constexpr default_marker defaulted{};
inline constexpr strict_marker strict{};

struct rules {
    std::string_view key{};
    std::string_view description{};
    std::optional<std::int64_t> minimum, maximum;
    std::optional<std::size_t> shortest, longest;
    bool has_default = false;
    bool strict_type = false;
};

// Public diagnostic and length-checking surface for custom leaf codecs.
// Preserves field locations, optional offsets, error budgets, and privacy.
class leaf_context {
    state& ctx;
public:
    explicit leaf_context(state& s) noexcept : ctx(s) {}
    leaf_context(const leaf_context&) = delete;
    leaf_context& operator=(const leaf_context&) = delete;

    const options& config() const noexcept { return ctx.config; }
    bool coerce(const rules& r) const noexcept {
        return !r.strict_type && ctx.config.types == typing::coerce;
    }
    void error(std::string_view code, std::string_view reason,
               std::optional<std::size_t> offset = {}) {
        ctx.error(code, reason, offset);
    }
    bool check_text_length(std::size_t count, const rules& r) {
        bool ok = true;
        if (r.shortest && count < *r.shortest) {
            ctx.error("string_too_short", "The string has too few characters");
            ok = false;
        }
        if (r.longest && count > *r.longest) {
            ctx.error("string_too_long", "The string has too many characters");
            ok = false;
        }
        return ok;
    }
    bool check_item_length(std::size_t count, const rules& r) {
        bool ok = true;
        if (r.shortest && count < *r.shortest) {
            ctx.error("too_short", "The collection has too few items");
            ok = false;
        }
        if (r.longest && count > *r.longest) {
            ctx.error("too_long", "The collection has too many items");
            ok = false;
        }
        return ok;
    }
};

// Reusable leaf-type codec customization hook shared by decode, encode, and
// schema generation. Domain types may either provide an ADL function
// `cx_leaf_codec(std::type_identity<T>)` returning a codec tag type or
// specialize `cx::model::impl::leaf_codec<T>`.
template<class T>
struct leaf_codec {};

template<class C, class T>
concept leaf_codec_for = requires(const value& v, T& out, const T& in,
                                  leaf_context& ctx, const rules& r) {
    { C::decode(v, out, ctx, r) } -> std::same_as<void>;
    { C::encode(in, ctx, r) } -> std::same_as<value>;
    { C::schema(r) } -> std::same_as<object>;
};

template<class T>
concept adl_leaf_codec = requires {
    cx_leaf_codec(std::type_identity<T>{});
} && leaf_codec_for<std::remove_cvref_t<decltype(cx_leaf_codec(std::type_identity<T>{}))>, T>;

template<class T>
concept custom_leaf = adl_leaf_codec<T> || leaf_codec_for<leaf_codec<T>, T>;

template<custom_leaf T>
struct resolve_leaf_codec {
    using type = leaf_codec<T>;
};

template<adl_leaf_codec T>
struct resolve_leaf_codec<T> {
    using type = std::remove_cvref_t<decltype(cx_leaf_codec(std::type_identity<T>{}))>;
};

template<custom_leaf T>
using resolved_leaf_codec = typename resolve_leaf_codec<T>::type;

template<class C>
consteval bool leaf_supports_length() {
    if constexpr (requires { { C::supports_length } -> std::convertible_to<bool>; })
        return static_cast<bool>(C::supports_length);
    return false;
}

template<class C>
consteval bool leaf_supports_bounds() {
    if constexpr (requires { { C::supports_bounds } -> std::convertible_to<bool>; })
        return static_cast<bool>(C::supports_bounds);
    return false;
}

template<auto Member>
struct descriptor {
    static_assert(std::is_member_object_pointer_v<decltype(Member)>);
    static constexpr auto member = Member;
    rules spec;

    constexpr descriptor alias(std::string_view key) const {
        auto f = *this;
        f.spec.key = key;
        return f;
    }
    constexpr descriptor describe(std::string_view text) const {
        auto f = *this;
        f.spec.description = text;
        return f;
    }
    constexpr descriptor ge(std::int64_t n) const {
        auto f = *this;
        f.spec.minimum = n;
        return f;
    }
    constexpr descriptor le(std::int64_t n) const {
        auto f = *this;
        f.spec.maximum = n;
        return f;
    }
    constexpr descriptor range(std::int64_t a, std::int64_t b) const {
        return ge(a).le(b);
    }
    constexpr descriptor length(std::size_t a, std::size_t b) const {
        auto f = *this;
        f.spec.shortest = a;
        f.spec.longest = b;
        return f;
    }
    constexpr descriptor defaulted() const {
        auto f = *this;
        f.spec.has_default = true;
        return f;
    }
    constexpr descriptor strict() const {
        auto f = *this;
        f.spec.strict_type = true;
        return f;
    }
};

template<auto Member>
constexpr auto field(std::string_view name) {
    descriptor<Member> d{};
    d.spec.key = name;
    return d;
}

template<class... D>
constexpr auto fields(D... ds) { return std::tuple<D...>(ds...); }

template<class T> struct nullable : std::false_type { using type = T; };
template<class T> struct nullable<std::optional<T>> : std::true_type { using type = T; };
template<class T> using inner = typename nullable<T>::type;

template<class T> struct sequence : std::false_type {};
template<class T, class A>
struct sequence<std::vector<T, A>> : std::true_type {
    static constexpr bool fixed = false;
};
template<class T, class A>
struct sequence<std::deque<T, A>> : std::true_type {
    static constexpr bool fixed = false;
};
template<class T, class A>
struct sequence<std::list<T, A>> : std::true_type {
    static constexpr bool fixed = false;
};
template<class T, class A>
struct sequence<std::forward_list<T, A>> : std::true_type {
    static constexpr bool fixed = false;
};
template<class T, std::size_t N>
struct sequence<std::array<T, N>> : std::true_type {
    static constexpr bool fixed = true;
    static constexpr std::size_t size = N;
};

template<class T> struct dictionary : std::false_type {};
template<class T, class C, class A>
struct dictionary<std::map<std::string, T, C, A>> : std::true_type {};
template<class T, class H, class E, class A>
struct dictionary<std::unordered_map<std::string, T, H, E, A>> : std::true_type {};
template<class T, class C, class A>
struct dictionary<std::map<std::u8string, T, C, A>> : std::true_type {};
template<class T, class H, class E, class A>
struct dictionary<std::unordered_map<std::u8string, T, H, E, A>> : std::true_type {};

template<class T>
inline constexpr bool numeric = std::is_arithmetic_v<T> && !std::same_as<T, bool>;

template<class T> struct duration_type : std::false_type {};
template<class R, class P> struct duration_type<std::chrono::duration<R, P>>
    : std::bool_constant<(std::integral<R> && !std::same_as<R, bool> && sizeof(R) <= 8)
                         || std::same_as<R, float> || std::same_as<R, double>> {};

template<class T> inline constexpr bool unsupported = false;

#ifdef CX_MODEL_REFLECTION
template<std::meta::info Member, class Annotation>
consteval auto annotations() {
    constexpr auto count = std::meta::annotations_of_with_type(Member, ^^Annotation).size();
    static_assert(count <= 1, "Use a single annotation of each kind per data member");
    if constexpr (count == 0) {
        return std::array<Annotation, 0>{};
    } else {
        constexpr auto info = std::meta::annotations_of_with_type(Member, ^^Annotation).front();
        return std::array{std::meta::extract<Annotation>(info)};
    }
}

template<std::meta::info Member>
consteval auto reflected_field() {
    static_assert(std::meta::has_identifier(Member) && !std::meta::is_bit_field(Member),
                  "Model reflection needs named, addressable public data members");
    constexpr auto pointer = &[:Member:];
    static constexpr auto names = annotations<Member, alias>();
    static constexpr auto limits = annotations<Member, bounds>();
    static constexpr auto lengths = annotations<Member, length>();
    return descriptor<pointer>{rules{
        .key = names.empty() ? std::meta::identifier_of(Member)
                             : std::string_view(names.front().name.data()),
        .description = {},
        .minimum = limits.empty() ? std::nullopt : std::optional(limits.front().minimum),
        .maximum = limits.empty() ? std::nullopt : std::optional(limits.front().maximum),
        .shortest = lengths.empty() ? std::nullopt : std::optional(lengths.front().minimum),
        .longest = lengths.empty() ? std::nullopt : std::optional(lengths.front().maximum),
        .has_default = !annotations<Member, default_marker>().empty(),
        .strict_type = !annotations<Member, strict_marker>().empty()
    }};
}

template<class T>
consteval auto reflect_fields() {
    constexpr auto access = std::meta::access_context::unprivileged();
    static_assert(std::is_aggregate_v<T> && !std::is_union_v<T> &&
                  std::meta::bases_of(^^T, access).empty(),
                  "Automatic reflection is limited to aggregates without bases");
    static constexpr auto members =
        std::define_static_array(std::meta::nonstatic_data_members_of(^^T, access));
    static constexpr auto descriptors = []<std::size_t... I>(std::index_sequence<I...>) {
        static constexpr auto keys = std::tuple{reflected_field<members[I]>()...};
        return keys;
    }(std::make_index_sequence<members.size()>{});
    return descriptors;
}
#endif

template<class T>
consteval auto members() {
    if constexpr (requires { T::cx_fields(); })
        return T::cx_fields();
    else if constexpr (requires { cx_fields(std::type_identity<T>{}); })
        return cx_fields(std::type_identity<T>{});
#ifdef CX_MODEL_REFLECTION
    else
        return reflect_fields<T>();
#else
    else
        static_assert(unsupported<T>,
                      "Provide a constexpr cx_fields() descriptor or compile with reflection");
#endif
}

template<class T, class D>
using member_type = std::remove_reference_t<decltype(std::declval<T&>().*D::member)>;

template<class T, class D>
constexpr bool valid_rules(const D& d) {
    using M = member_type<T, D>;
    using V = inner<M>;
    static_assert(!std::is_const_v<M> && !std::is_volatile_v<M>,
                  "A model field must be writable");
    const auto& r = d.spec;
    if (r.key.empty()) return false;
    constexpr bool allows_bounds = numeric<V> || std::same_as<V, std::byte>
        || duration_type<V>::value || [] {
        if constexpr (custom_leaf<V>)
            return leaf_supports_bounds<resolved_leaf_codec<V>>();
        else
            return false;
    }();
    constexpr bool allows_length = std::same_as<V, std::string> || std::same_as<V, std::u8string>
        || std::same_as<V, std::u16string> || std::same_as<V, std::u32string> || std::same_as<V, std::wstring>
        || std::same_as<V, ::cx::Buffer> || sequence<V>::value || dictionary<V>::value || [] {
        if constexpr (custom_leaf<V>)
            return leaf_supports_length<resolved_leaf_codec<V>>();
        else
            return false;
    }();
    if ((r.minimum || r.maximum) && !allows_bounds) return false;
    if ((r.shortest || r.longest) && !allows_length) return false;
    if (r.minimum && r.maximum && *r.minimum > *r.maximum) return false;
    if (r.shortest && r.longest && *r.shortest > *r.longest) return false;
    if constexpr (sequence<V>::value) {
        if constexpr (sequence<V>::fixed) {
            if (r.shortest && *r.shortest > sequence<V>::size) return false;
            if (r.longest && *r.longest < sequence<V>::size) return false;
        }
    }
    return true;
}


constexpr bool unique_keys() { return true; }
template<class First, class... Rest>
constexpr bool unique_keys(const First& first, const Rest&... rest) {
    return ((first.spec.key != rest.spec.key) && ...) && unique_keys(rest...);
}

template<class T, class Tuple>
consteval bool valid_fields(const Tuple& desc) {
    return std::apply([](const auto&... d) {
        return (valid_rules<T>(d) && ...) && unique_keys(d...);
    }, desc);
}

template<class...> struct unique_descriptors : std::true_type {};
template<class D, class... Rest>
struct unique_descriptors<D, Rest...> : std::bool_constant<
    ((!std::same_as<D, Rest>) && ...) && unique_descriptors<Rest...>::value> {};

template<class T>
inline constexpr auto layout = [] {
    static_assert(std::is_class_v<T> && !std::is_union_v<T>, "Models must be records");
    constexpr auto desc = members<T>();
    static_assert(std::apply([](auto... d) {
        return unique_descriptors<decltype(d)...>::value;
    }, desc), "A member cannot be bound twice");
    static_assert(valid_fields<T>(desc), "Duplicate key, empty key, or invalid field constraint");
    return desc;
}();

template<class T, class F>
constexpr void visit_fields(F&& f) {
    std::apply([&](const auto&... field_) { (f(field_), ...); }, layout<T>);
}

} // namespace cx::model::impl
#ifdef CX_MODEL_REFLECTION
#undef CX_MODEL_REFLECTION
#endif
