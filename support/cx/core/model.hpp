#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "io.hpp"
#if __has_include(<nlohmann/json.hpp>)
#include <nlohmann/json.hpp>
#else
#include "../../../third_party/include/nlohmann/json.hpp"
#endif
#include <charconv>
#include <tuple>
#include <set>
#ifdef CX_CORE_REFLECTION
#include <meta>
#endif

namespace cx::core {
struct Issue { std::string code, pointer; };
struct Problems { std::vector<Issue> issues; bool truncated = false; };
template<class T> using Validated = std::expected<T, Problems>;
enum class Conversion { strict, integer_strings };
struct Decode { Limits limits{}; Conversion conversion = Conversion::strict; };
template<class T> struct Model;
template<class M> struct Field {
    std::string_view name;
    M member;
};
template<class M> constexpr Field<M> field(std::string_view name, M member) {
    return {name, member};
}
namespace json {
using Value = nlohmann::json;

namespace detail {
template<class T> struct optional : std::false_type {};
template<class T> struct optional<std::optional<T>> : std::true_type { using type = T; };
template<class T> struct array : std::false_type {};
template<class T> struct array<std::vector<T>> : std::true_type { using type = T; };
template<class T> struct bounded : std::false_type {};
template<Integer T,T L,T H> struct bounded<Bounded<T,L,H>> : std::true_type {};

template<class T> T initial() {
    if constexpr (bounded<T>::value) return *T::make(T::minimum);
    else return T{};
}

template<class T, class Visit>
void members(T& object, Visit visit) {
    using U = std::remove_cv_t<T>;
    if constexpr (requires { Model<U>::fields; }) {
        std::apply([&](auto... f) { (visit(f.name, object.*(f.member)), ...); }, Model<U>::fields);
    }
#ifdef CX_CORE_REFLECTION
    else {
        constexpr auto ctx = std::meta::access_context::current();
        template for (constexpr auto m : std::define_static_array(
                          std::meta::nonstatic_data_members_of(^^U, ctx))) {
            visit(std::meta::identifier_of(m), object.[:m:]);
        }
    }
#else
    else static_assert(sizeof(T) == 0, "Supply Model<T>::fields or enable CXC reflection");
#endif
}

inline std::string pointer(std::string prefix, std::string_view key) {
    prefix += '/';
    for (char ch : key) {
        if (ch == '~') prefix += "~0";
        else if (ch == '/') prefix += "~1";
        else prefix += ch;
    }
    return prefix;
}
struct Reader {
    Decode options;
    Problems errors;
    void issue(std::string code, const std::string& path) {
        if (errors.issues.size() < options.limits.errors)
            errors.issues.push_back({std::move(code), path});
        else errors.truncated = true;
    }
    template<class T> void read(const Value& input, T& target, const std::string& path) {
        if (errors.truncated) return;
        if constexpr (optional<T>::value) {
            if (input.is_null()) target.reset();
            else read(input, target.emplace(initial<typename optional<T>::type>()), path);
        } else if constexpr (array<T>::value) {
            if (!input.is_array()) return issue("cx.model.type", path);
            target.clear();
            for (std::size_t i = 0; i < input.size() && !errors.truncated; ++i) {
                auto item = initial<typename T::value_type>();
                read(input[i], item, pointer(path, std::to_string(i)));
                target.push_back(std::move(item));
            }
        } else if constexpr (std::same_as<T,std::string>) {
            if (!input.is_string()) return issue("cx.model.type", path);
            target = input.get<std::string>();
        } else if constexpr (std::same_as<T,bool>) {
            if (!input.is_boolean()) return issue("cx.model.type", path);
            target = input.get<bool>();
        } else if constexpr (Integer<T> || bounded<T>::value) {
            auto assign = [&](auto value) {
                if constexpr (bounded<T>::value) {
                    auto checked = T::make(value);
                    if (checked) target = *checked;
                    else issue(std::string(checked.error().code()), path);
                } else if (std::in_range<T>(value)) target = static_cast<T>(value);
                else issue("cx.core.out_of_range", path);
            };
            if (input.is_number_unsigned()) assign(input.get<std::uint64_t>());
            else if (input.is_number_integer()) assign(input.get<std::int64_t>());
            else if (options.conversion == Conversion::integer_strings && input.is_string()) {
                const auto& s = input.get_ref<const std::string&>();
                auto convert = [&](auto value) {
                    auto end = s.data() + s.size();
                    auto parsed = std::from_chars(s.data(), end, value);
                    if (parsed.ec != std::errc{} || parsed.ptr != end) issue("cx.model.type", path);
                    else assign(value);
                };
                if (s.starts_with('-')) convert(std::int64_t{});
                else convert(std::uint64_t{});
            } else issue("cx.model.type", path);
        } else {
            if (!input.is_object()) return issue("cx.model.type", path);
            std::set<std::string_view> known;
            auto before = errors.issues.size();
            members(target, [&](std::string_view name, auto& member) {
                const auto pos = pointer(path, name);
                if (!known.insert(name).second) return issue("cx.model.alias", pos);
                auto it = input.find(name);
                if (it != input.end()) read(*it, member, pos);
                else if constexpr (!optional<std::remove_cvref_t<decltype(member)>>::value)
                    issue("cx.model.required", pos);
                else member.reset();
            });
            for (auto it = input.begin(); it != input.end() && !errors.truncated; ++it)
                if (!known.contains(it.key())) issue("cx.model.extra", pointer(path, it.key()));
            if constexpr (requires { Model<T>::valid(std::as_const(target)); }) {
                if (!errors.truncated && errors.issues.size() == before &&
                    !Model<T>::valid(std::as_const(target))) issue("cx.model.rule", path);
            }
        }
    }
};

template<class T> Value encode(const T& x) {
    if constexpr (optional<T>::value) return x ? encode(*x) : Value(nullptr);
    else if constexpr (bounded<T>::value) return x.value();
    else if constexpr (array<T>::value) {
        auto out = Value::array();
        for (const auto& item : x) out.push_back(encode(item));
        return out;
    } else if constexpr (Integer<T> || std::same_as<T,bool> || std::same_as<T,std::string>) return x;
    else {
        auto out = Value::object();
        members(x, [&](std::string_view name, const auto& member) {
            out[std::string(name)] = encode(member);
        });
        return out;
    }
}

template<class T> Value describe() {
    if constexpr (optional<T>::value)
        return {{"anyOf", Value::array({describe<typename optional<T>::type>(), Value{{"type","null"}}})}};
    else if constexpr (bounded<T>::value)
        return {{"type","integer"},{"minimum",T::minimum},{"maximum",T::maximum}};
    else if constexpr (Integer<T>)
        return {{"type","integer"},{"minimum",std::numeric_limits<T>::min()},
                {"maximum",std::numeric_limits<T>::max()}};
    else if constexpr (std::same_as<T,bool>) return {{"type","boolean"}};
    else if constexpr (std::same_as<T,std::string>) return {{"type","string"}};
    else if constexpr (array<T>::value)
        return {{"type","array"},{"items",describe<typename array<T>::type>()}};
    else {
        T sample{};
        Value out{{"type","object"},{"properties", Value::object()},
                  {"required",Value::array()},{"additionalProperties",false}};
        members(sample, [&](std::string_view name, const auto& member) {
            using M = std::remove_cvref_t<decltype(member)>;
            if (out["properties"].contains(name)) throw std::invalid_argument("duplicate alias");
            out["properties"][std::string(name)] = describe<M>();
            if constexpr (!optional<M>::value) out["required"].push_back(std::string(name));
        });
        if constexpr (requires { Model<T>::valid(std::as_const(sample)); })
            out["x-cx-runtime-rule"] = true;
        return out;
    }
}
} // namespace detail

template<class T> [[nodiscard]] Validated<T> parse(std::string_view text, Decode options = {}) {
    detail::Reader reader{options,{}};
    auto fail = [&](const char* code) -> Validated<T> {
        reader.issue(code, "");
        return std::unexpected(std::move(reader.errors));
    };
    if (text.size() > options.limits.bytes) return fail("cx.core.limit");
    if (text.find(char{}) != text.npos) return fail("cx.model.syntax");
    struct TooDeep {};
    struct Duplicate {};
    std::vector<std::set<std::string>> keys;
    Value doc;
    try {
        doc = Value::parse(text, [&](int depth, Value::parse_event_t event, Value& value) {
            using Event = Value::parse_event_t;
            if ((event == Event::object_start || event == Event::array_start) &&
                static_cast<unsigned>(depth) >= std::min(128u,options.limits.depth)) throw TooDeep{};
            if (event == Event::object_start) keys.emplace_back();
            if (event == Event::object_end) keys.pop_back();
            if (event == Event::key && !keys.back().insert(value.get<std::string>()).second)
                throw Duplicate{};
            return true;
        });
    } catch (TooDeep&) { return fail("cx.core.limit"); }
      catch (Duplicate&) { return fail("cx.model.duplicate"); }
      catch (const Value::exception&) { return fail("cx.model.syntax"); }
    auto result = detail::initial<T>();
    reader.read(doc, result, "");
    if (!reader.errors.issues.empty() || reader.errors.truncated)
        return std::unexpected(std::move(reader.errors));
    return result;
}

template<class T> [[nodiscard]] Result<std::string> encode(const T& x) {
    try {
        auto text = detail::encode(x).dump();
        if (!parse<T>(text)) return std::unexpected(Error{Errc::invalid_state});
        return text;
    } catch (const Value::exception&) { return std::unexpected(Error{Errc::invalid_utf8}); }
}
template<class T> [[nodiscard]] Result<std::string> schema() {
    try { return detail::describe<T>().dump(); }
    catch (const std::invalid_argument&) { return std::unexpected(Error{Errc::invalid_state}); }
    catch (const Value::exception&) { return std::unexpected(Error{Errc::invalid_utf8}); }
}
} // namespace json

template<class T> auto File::json(Limits limit) const {
    auto s = text(limit);
    if (!s) return Validated<T>(std::unexpected(Problems{{{std::string(s.error().code()),""}},false}));
    return json::parse<T>(*s, Decode{limit});
}
} // namespace cx::core
