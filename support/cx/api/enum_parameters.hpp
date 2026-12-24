// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/api/parameters.hpp>

#include <concepts>
#include <cstddef>
#include <expected>
#include <functional>
#include <initializer_list>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace cx::api {

template<class E>
requires std::is_enum_v<E>
struct EnumValue {
    std::string external;
    E value{};
};

namespace enum_detail {

template<class T>
inline constexpr bool supported_enum_target = std::is_enum_v<parameter_detail::scalar_type<T>>;

template<class E>
[[nodiscard]] inline std::expected<void, ParameterError> validate_entries(
    ParameterLocation location, std::string_view name, std::span<const EnumValue<E>> entries) {
    if (entries.empty()) {
        return std::unexpected(parameter_detail::failure(
            location, name, "invalid_enum_mapping",
            "Enum parameter mapping must contain at least one entry"));
    }
    for (std::size_t i = 0; i < entries.size(); ++i) {
        for (std::size_t j = i + 1; j < entries.size(); ++j) {
            if (entries[i].external == entries[j].external) {
                return std::unexpected(parameter_detail::failure(
                    location, name, "duplicate_enum_mapping",
                    "Enum parameter mapping contains duplicate external values"));
            }
        }
    }
    return {};
}

template<class E>
[[nodiscard]] inline std::optional<E> lookup_enum(
    std::span<const EnumValue<E>> entries, std::string_view text) noexcept {
    for (const auto& entry : entries) {
        if (entry.external == text) return entry.value;
    }
    return std::nullopt;
}

template<class E>
[[nodiscard]] inline cx::json::value build_enum_schema(std::span<const EnumValue<E>> entries) {
    cx::json::array values;
    values.reserve(entries.size());
    for (const auto& entry : entries) {
        values.push_back(cx::json::value(entry.external));
    }
    cx::json::object schema;
    schema.emplace("type", cx::json::value("string"));
    schema.emplace("enum", cx::json::value(std::move(values)));
    return cx::json::value(std::move(schema));
}

template<class T>
[[nodiscard]] inline std::expected<T, ParameterError> parse_from_raw(
    std::optional<std::string_view> value, ParameterLocation location, std::string_view name,
    std::span<const EnumValue<parameter_detail::scalar_type<T>>> entries) {
    static_assert(supported_enum_target<T>,
        "Enum parameter type must be an enum or std::optional of an enum");
    if (const auto valid = validate_entries(location, name, entries); !valid) {
        return std::unexpected(valid.error());
    }
    if constexpr (parameter_detail::optional_value<T>::optional) {
        if (!value) return T{};
        auto parsed = parse_from_raw<parameter_detail::scalar_type<T>>(value, location, name, entries);
        if (!parsed) return std::unexpected(std::move(parsed.error()));
        return T{*parsed};
    } else {
        if (!value) {
            return std::unexpected(parameter_detail::failure(
                location, name, "missing", "Parameter is required"));
        }
        if (const auto matched = lookup_enum(entries, *value); matched) {
            return *matched;
        }
        return std::unexpected(parameter_detail::failure(
            location, name, "invalid_enum", "Expected a declared enum value"));
    }
}

template<class T, class RawFn>
[[nodiscard]] inline std::expected<T, ParameterError> extract_with_raw(
    ParameterLocation location, std::string_view name,
    std::span<const EnumValue<parameter_detail::scalar_type<T>>> entries, RawFn&& fetch_raw) {
    static_assert(supported_enum_target<T>,
        "Enum parameter type must be an enum or std::optional of an enum");
    if (const auto valid = validate_entries(location, name, entries); !valid) {
        return std::unexpected(valid.error());
    }
    auto raw = std::forward<RawFn>(fetch_raw)();
    if (!raw) return std::unexpected(std::move(raw.error()));
    using Raw = typename decltype(raw)::value_type;
    if constexpr (parameter_detail::optional_value<Raw>::optional) {
        if (!raw->has_value()) return T{};
        return parse_from_raw<T>(std::string_view(**raw), location, name, entries);
    } else {
        return parse_from_raw<T>(std::string_view(*raw), location, name, entries);
    }
}

template<class Binding>
inline void check_duplicate_names(std::size_t index, const Binding& candidate,
    const std::vector<std::pair<ParameterLocation, std::string>>& seen, ParameterErrors& errors) {
    for (std::size_t i = 0; i < index; ++i) {
        if (seen[i].first == candidate.location() &&
            parameter_detail::same_name(candidate.location(), seen[i].second, candidate.name())) {
            errors.push_back(parameter_detail::failure(
                candidate.location(), candidate.name(), "duplicate",
                "Duplicate parameter name"));
            return;
        }
    }
}

} // namespace enum_detail

template<class E>
requires std::is_enum_v<E>
class EnumMapping {
public:
    EnumMapping() = default;
    explicit EnumMapping(std::vector<EnumValue<E>> entries) : entries_(std::move(entries)) {}
    EnumMapping(std::initializer_list<EnumValue<E>> entries) : entries_(entries) {}
    explicit EnumMapping(std::span<const EnumValue<E>> entries)
        : entries_(entries.begin(), entries.end()) {}

    [[nodiscard]] static std::expected<EnumMapping, ParameterError> create(
        std::span<const EnumValue<E>> entries,
        ParameterLocation location = ParameterLocation::query,
        std::string_view name = {}) {
        if (const auto valid = enum_detail::validate_entries(location, name, entries); !valid) {
            return std::unexpected(valid.error());
        }
        return EnumMapping(entries);
    }

    [[nodiscard]] static std::expected<EnumMapping, ParameterError> create(
        std::initializer_list<EnumValue<E>> entries,
        ParameterLocation location = ParameterLocation::query,
        std::string_view name = {}) {
        return create(std::span<const EnumValue<E>>(entries.begin(), entries.size()), location, name);
    }

    [[nodiscard]] std::expected<void, ParameterError> validate(
        ParameterLocation location = ParameterLocation::query, std::string_view name = {}) const {
        return enum_detail::validate_entries<E>(location, name, entries_);
    }

    [[nodiscard]] std::optional<E> find(std::string_view external) const noexcept {
        return enum_detail::lookup_enum<E>(entries_, external);
    }

    [[nodiscard]] std::span<const EnumValue<E>> entries() const noexcept { return entries_; }

private:
    std::vector<EnumValue<E>> entries_;
};

template<class T>
[[nodiscard]] inline std::expected<T, ParameterError> parse_enum_parameter(
    std::optional<std::string_view> value, std::string_view location, std::string_view name,
    std::span<const EnumValue<parameter_detail::scalar_type<T>>> entries) {
    static_assert(enum_detail::supported_enum_target<T>,
        "Enum parameter type must be an enum or std::optional of an enum");
    if (entries.empty()) {
        return std::unexpected(ParameterError{std::string(location), std::string(name),
            "invalid_enum_mapping", "Enum parameter mapping must contain at least one entry", {}});
    }
    for (std::size_t i = 0; i < entries.size(); ++i) {
        for (std::size_t j = i + 1; j < entries.size(); ++j) {
            if (entries[i].external == entries[j].external) {
                return std::unexpected(ParameterError{std::string(location), std::string(name),
                    "duplicate_enum_mapping",
                    "Enum parameter mapping contains duplicate external values", {}});
            }
        }
    }
    if constexpr (parameter_detail::optional_value<T>::optional) {
        if (!value) return T{};
        auto parsed = parse_enum_parameter<parameter_detail::scalar_type<T>>(
            value, location, name, entries);
        if (!parsed) return std::unexpected(std::move(parsed.error()));
        return T{*parsed};
    } else {
        if (!value) {
            return std::unexpected(ParameterError{std::string(location), std::string(name),
                "missing", "Parameter is required", {}});
        }
        if (const auto matched = enum_detail::lookup_enum(entries, *value); matched) {
            return *matched;
        }
        return std::unexpected(ParameterError{std::string(location), std::string(name),
            "invalid_enum", "Expected a declared enum value", {}});
    }
}

template<class T>
[[nodiscard]] inline std::expected<T, ParameterError> parse_enum_parameter(
    std::optional<std::string_view> value, std::string_view location, std::string_view name,
    const EnumMapping<parameter_detail::scalar_type<T>>& mapping) {
    return parse_enum_parameter<T>(value, location, name, mapping.entries());
}

template<class T>
[[nodiscard]] inline std::expected<T, ParameterError> path_enum_parameter(
    std::string_view name, std::optional<std::string_view> value,
    std::span<const EnumValue<parameter_detail::scalar_type<T>>> entries) {
    return enum_detail::parse_from_raw<T>(value, ParameterLocation::path, name, entries);
}

template<class T>
[[nodiscard]] inline std::expected<T, ParameterError> path_enum_parameter(
    std::string_view name, std::optional<std::string_view> value,
    const EnumMapping<parameter_detail::scalar_type<T>>& mapping) {
    return path_enum_parameter<T>(name, value, mapping.entries());
}

template<class T>
[[nodiscard]] inline std::expected<T, ParameterError> query_enum_parameter(
    const cx::http::Query& query, std::string_view name,
    std::span<const EnumValue<parameter_detail::scalar_type<T>>> entries) {
    using Raw = std::conditional_t<parameter_detail::optional_value<T>::optional,
        std::optional<std::string>, std::string>;
    return enum_detail::extract_with_raw<T>(ParameterLocation::query, name, entries,
        [&] { return query_parameter<Raw>(query, name); });
}

template<class T>
[[nodiscard]] inline std::expected<T, ParameterError> query_enum_parameter(
    const cx::http::Query& query, std::string_view name,
    const EnumMapping<parameter_detail::scalar_type<T>>& mapping) {
    return query_enum_parameter<T>(query, name, mapping.entries());
}

template<class T>
[[nodiscard]] inline std::expected<T, ParameterError> path_enum_parameter(
    const RequestContext& context, std::string_view name,
    std::span<const EnumValue<parameter_detail::scalar_type<T>>> entries) {
    return enum_detail::extract_with_raw<T>(ParameterLocation::path, name, entries,
        [&] { return path_parameter<std::string>(context, name); });
}

template<class T>
[[nodiscard]] inline std::expected<T, ParameterError> path_enum_parameter(
    const RequestContext& context, std::string_view name,
    const EnumMapping<parameter_detail::scalar_type<T>>& mapping) {
    return path_enum_parameter<T>(context, name, mapping.entries());
}

template<class T>
[[nodiscard]] inline std::expected<T, ParameterError> query_enum_parameter(
    const RequestContext& context, std::string_view name,
    std::span<const EnumValue<parameter_detail::scalar_type<T>>> entries) {
    using Raw = std::conditional_t<parameter_detail::optional_value<T>::optional,
        std::optional<std::string>, std::string>;
    return enum_detail::extract_with_raw<T>(ParameterLocation::query, name, entries,
        [&] { return query_parameter<Raw>(context, name); });
}

template<class T>
[[nodiscard]] inline std::expected<T, ParameterError> query_enum_parameter(
    const RequestContext& context, std::string_view name,
    const EnumMapping<parameter_detail::scalar_type<T>>& mapping) {
    return query_enum_parameter<T>(context, name, mapping.entries());
}

template<class T>
[[nodiscard]] inline std::expected<T, ParameterError> header_enum_parameter(
    const RequestContext& context, std::string_view name,
    std::span<const EnumValue<parameter_detail::scalar_type<T>>> entries) {
    using Raw = std::conditional_t<parameter_detail::optional_value<T>::optional,
        std::optional<std::string>, std::string>;
    return enum_detail::extract_with_raw<T>(ParameterLocation::header, name, entries,
        [&] { return header_parameter<Raw>(context, name); });
}

template<class T>
[[nodiscard]] inline std::expected<T, ParameterError> header_enum_parameter(
    const RequestContext& context, std::string_view name,
    const EnumMapping<parameter_detail::scalar_type<T>>& mapping) {
    return header_enum_parameter<T>(context, name, mapping.entries());
}

template<class T, ParameterLocation Location>
class EnumParameterBinding {
    static_assert(enum_detail::supported_enum_target<T>,
        "Enum parameter type must be an enum or std::optional of an enum");
    static_assert(Location == ParameterLocation::path ||
                  Location == ParameterLocation::query ||
                  Location == ParameterLocation::header,
        "Enum parameter bindings support path, query, or header locations");

public:
    using value_type = T;
    using enum_type = parameter_detail::scalar_type<T>;

    EnumParameterBinding(std::string name, EnumMapping<enum_type> mapping,
                         std::string description = {})
        : name_(std::move(name)),
          mapping_(std::move(mapping)),
          description_(std::move(description)) {}

    [[nodiscard]] static constexpr ParameterLocation location() noexcept { return Location; }
    [[nodiscard]] const std::string& name() const noexcept { return name_; }
    [[nodiscard]] const std::string& description() const noexcept { return description_; }
    [[nodiscard]] const EnumMapping<enum_type>& mapping() const noexcept { return mapping_; }
    [[nodiscard]] static constexpr bool required() noexcept {
        return Location == ParameterLocation::path || !parameter_detail::optional_value<T>::optional;
    }

    [[nodiscard]] std::expected<ParameterSpec, ParameterError> spec() const {
        if (const auto valid = mapping_.validate(Location, name_); !valid) {
            return std::unexpected(valid.error());
        }
        ParameterSpec out;
        out.name = name_;
        out.location = Location;
        out.required = required();
        out.schema = enum_detail::build_enum_schema<enum_type>(mapping_.entries());
        out.description = description_;
        return out;
    }

    [[nodiscard]] std::expected<T, ParameterError> bind(const RequestContext& context) const {
        if constexpr (Location == ParameterLocation::path) {
            return path_enum_parameter<T>(context, name_, mapping_);
        } else if constexpr (Location == ParameterLocation::query) {
            return query_enum_parameter<T>(context, name_, mapping_);
        } else {
            return header_enum_parameter<T>(context, name_, mapping_);
        }
    }

private:
    std::string name_;
    EnumMapping<enum_type> mapping_;
    std::string description_;
};

template<class T>
[[nodiscard]] inline EnumParameterBinding<T, ParameterLocation::path> enum_path(
    std::string name, EnumMapping<parameter_detail::scalar_type<T>> mapping,
    std::string description = {}) {
    return {std::move(name), std::move(mapping), std::move(description)};
}

template<class T>
[[nodiscard]] inline EnumParameterBinding<T, ParameterLocation::path> enum_path(
    std::string name, std::span<const EnumValue<parameter_detail::scalar_type<T>>> entries,
    std::string description = {}) {
    return {std::move(name), EnumMapping<parameter_detail::scalar_type<T>>(entries),
            std::move(description)};
}

template<class T>
[[nodiscard]] inline EnumParameterBinding<T, ParameterLocation::query> enum_query(
    std::string name, EnumMapping<parameter_detail::scalar_type<T>> mapping,
    std::string description = {}) {
    return {std::move(name), std::move(mapping), std::move(description)};
}

template<class T>
[[nodiscard]] inline EnumParameterBinding<T, ParameterLocation::query> enum_query(
    std::string name, std::span<const EnumValue<parameter_detail::scalar_type<T>>> entries,
    std::string description = {}) {
    return {std::move(name), EnumMapping<parameter_detail::scalar_type<T>>(entries),
            std::move(description)};
}

template<class T>
[[nodiscard]] inline EnumParameterBinding<T, ParameterLocation::header> enum_header(
    std::string name, EnumMapping<parameter_detail::scalar_type<T>> mapping,
    std::string description = {}) {
    return {std::move(name), std::move(mapping), std::move(description)};
}

template<class T>
[[nodiscard]] inline EnumParameterBinding<T, ParameterLocation::header> enum_header(
    std::string name, std::span<const EnumValue<parameter_detail::scalar_type<T>>> entries,
    std::string description = {}) {
    return {std::move(name), EnumMapping<parameter_detail::scalar_type<T>>(entries),
            std::move(description)};
}

template<class... Bindings>
[[nodiscard]] inline std::expected<std::tuple<typename Bindings::value_type...>, ParameterErrors>
bind_enum_parameters(const RequestContext& context, const Bindings&... bindings) {
    ParameterErrors errors;
    std::vector<std::pair<ParameterLocation, std::string>> seen;
    seen.reserve(sizeof...(Bindings));
    (seen.emplace_back(bindings.location(), bindings.name()), ...);

    std::size_t idx = 0;
    ([&](const auto& binding) {
        enum_detail::check_duplicate_names(idx++, binding, seen, errors);
    }(bindings), ...);

    auto results = std::tuple<std::expected<typename Bindings::value_type, ParameterError>...>(
        bindings.bind(context)...);
    std::apply([&](auto&... item) {
        ([&](auto& entry) {
            if (!entry) errors.push_back(std::move(entry.error()));
        }(item), ...);
    }, results);

    if (!errors.empty()) return std::unexpected(std::move(errors));
    return std::apply([](auto&... item) {
        return std::tuple<typename Bindings::value_type...>(std::move(*item)...);
    }, results);
}

template<class... Bindings>
[[nodiscard]] inline std::expected<std::vector<ParameterSpec>, ParameterErrors>
collect_enum_parameter_specs(const Bindings&... bindings) {
    ParameterErrors errors;
    std::vector<std::pair<ParameterLocation, std::string>> seen;
    seen.reserve(sizeof...(Bindings));
    (seen.emplace_back(bindings.location(), bindings.name()), ...);

    std::vector<ParameterSpec> specs;
    specs.reserve(sizeof...(Bindings));
    std::size_t idx = 0;
    ([&](const auto& binding) {
        enum_detail::check_duplicate_names(idx++, binding, seen, errors);
        auto spec = binding.spec();
        if (!spec) {
            errors.push_back(std::move(spec.error()));
        } else {
            specs.push_back(std::move(*spec));
        }
    }(bindings), ...);

    if (!errors.empty()) return std::unexpected(std::move(errors));
    return specs;
}

// Register owning enum bindings through the same Application::add used by
// App, RouteGroup and RouteGroupComposition. The wire spellings in the mapping
// are also the OpenAPI enum values; no underlying integer conversion is used.
template<class Application, class... Bindings, class F>
[[nodiscard]] std::expected<void, AppError> add_enum_parameters(
    Application& app, RouteSpec spec, std::tuple<Bindings...> bindings, F&& callable) {
    auto declared = std::apply([](const auto&... binding) {
        return collect_enum_parameter_specs(binding...);
    }, bindings);
    if (!declared) {
        const auto& error = declared.error().front();
        return std::unexpected(AppError{AppErrorCode::invalid_metadata,
            error.location + "." + error.name + ": " + error.message, {}});
    }
    for (const auto& next : *declared) {
        const auto matches = std::count_if(spec.parameters.begin(), spec.parameters.end(),
            [&](const auto& item) {
                return item.location == next.location &&
                    parameter_detail::same_name(next.location, item.name, next.name);
            });
        if (matches > 1)
            return std::unexpected(AppError{AppErrorCode::invalid_metadata,
                "Duplicate parameter metadata for enum descriptor", {}});
        auto existing = std::find_if(spec.parameters.begin(), spec.parameters.end(),
            [&](const auto& item) {
                return item.location == next.location &&
                    parameter_detail::same_name(next.location, item.name, next.name);
            });
        if (existing == spec.parameters.end()) spec.parameters.push_back(next);
        else {
            auto replacement = next;
            if (replacement.description.empty()) replacement.description = existing->description;
            *existing = std::move(replacement);
        }
    }
    if (spec.responses.empty()) spec.responses.push_back({200, "Success", {}});
    for (const auto status : {422u, 500u}) {
        if (std::none_of(spec.responses.begin(), spec.responses.end(),
            [status](const auto& item) { return item.status == status; }))
            spec.responses.push_back({status,
                status == 422 ? "Invalid request parameters" : "Internal Server Error",
                BodySpec{"application/problem+json", parameter_problem_schema(), true}});
    }
    auto handler = [bindings = std::move(bindings),
        function = std::make_shared<std::decay_t<F>>(std::forward<F>(callable))]
        (const RequestContext& context) -> cx::http::Response {
        try {
            auto values = std::apply([&](const auto&... binding) {
                return bind_enum_parameters(context, binding...);
            }, bindings);
            if (!values) return parameter_error_response(values.error());
            return std::apply([&](auto&... value) -> cx::http::Response {
                if constexpr (std::is_invocable_r_v<cx::http::Response,
                    std::decay_t<F>&, const RequestContext&, typename Bindings::value_type...>)
                    return std::invoke(*function, context, std::move(value)...);
                else {
                    static_assert(std::is_invocable_r_v<cx::http::Response,
                        std::decay_t<F>&, typename Bindings::value_type...>,
                        "Enum handler must return Response and accept (Context, T...) or (T...)");
                    return std::invoke(*function, std::move(value)...);
                }
            }, *values);
        } catch (const HttpError& error) {
            return http_error_response(error);
        } catch (...) {
            return internal_error_response();
        }
    };
    return app.add(std::move(spec), std::move(handler));
}

} // namespace cx::api
