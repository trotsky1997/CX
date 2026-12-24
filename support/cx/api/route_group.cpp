// SPDX-License-Identifier: Apache-2.0
#include <cx/api/route_group.hpp>
#include <algorithm>
#include <string_view>
#include <utility>

namespace cx::api {
namespace {

AppError invalid(std::string detail) {
    return {AppErrorCode::invalid_metadata, std::move(detail), {}};
}
bool clean_text(std::string_view text) {
    if (!cx::TextView::check(text)) return false;
    return std::ranges::none_of(text, [](unsigned char c) { return c < 0x20 || c == 0x7f; });
}
bool identifier(std::string_view name) {
    const auto alpha = [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; };
    if (name.empty() || !alpha(name.front())) return false;
    return std::ranges::all_of(name, [&](char c) { return alpha(c) || (c >= '0' && c <= '9'); });
}

// Validate only the API spelling needed for prefix composition. Actual route
// insertion, matching, ambiguity and capacity remain App/CoreHTTP's job.
std::expected<std::vector<std::string>, AppError> path_parameters(std::string_view path,
                                                                 std::string_view field) {
    const auto bad = [&](std::string detail) {
        return std::unexpected(invalid(std::string(field) + ": " + std::move(detail)));
    };
    if (path.empty() || path.front() != '/') return bad("expected an absolute API path beginning with '/'");
    if (std::ranges::any_of(path, [](unsigned char c) {
        return c <= 0x20 || c >= 0x7f || c == '?' || c == '#' || c == '\\';
    })) return bad("path contains a query, fragment, backslash or invalid path byte");
    std::vector<std::string> names;
    if (path == "/") return names;
    std::size_t begin = 1;
    while (begin <= path.size()) {
        const auto slash = path.find('/', begin);
        const auto part = path.substr(begin, slash == path.npos ? path.size() - begin : slash - begin);
        if (part.empty()) return bad("empty segments and trailing '/' are not supported");
        if (part == "." || part == "..") return bad("dot segments are not supported");
        if (part.front() == '{' && part.back() == '}') {
            const auto name = part.substr(1, part.size() - 2);
            if (!identifier(name)) return bad("expected a whole {name} segment using an identifier");
            if (std::ranges::any_of(names, [&](const std::string& item) { return item == name; }))
                return bad("duplicate path parameter '" + std::string(name) + "'");
            names.emplace_back(name);
        } else if (part.front() == ':' || part.find_first_of("{}") != part.npos) {
            return bad("path parameters must be whole {name} segments");
        }
        if (slash == path.npos) break;
        begin = slash + 1;
    }
    return names;
}

std::string compose_path(std::string_view prefix, std::string_view path) {
    if (prefix.empty()) return std::string(path);
    if (path.empty() || path == "/") return std::string(prefix);
    return std::string(prefix) + std::string(path);
}
bool same_parameter(const ParameterSpec& a, const ParameterSpec& b) {
    if (a.location != b.location) return false;
    return a.location == ParameterLocation::header ? cx::http::detail::ascii_iequals(a.name, b.name) : a.name == b.name;
}
std::expected<void, AppError> parameter_layer(const std::vector<ParameterSpec>& parameters,
                                              std::string_view field) {
    for (std::size_t i = 0; i < parameters.size(); ++i) {
        const auto& item = parameters[i];
        const auto label = std::string(field) + '[' + std::to_string(i) + ']';
        if (item.name.empty() || !clean_text(item.name))
            return std::unexpected(invalid(label + ": parameter name must be nonempty UTF-8 without control bytes"));
        switch (item.location) {
        case ParameterLocation::path:
            if (!identifier(item.name) || !item.required)
                return std::unexpected(invalid(label + ": path parameters require an identifier name and required=true"));
            break;
        case ParameterLocation::header:
            if (!cx::http::detail::is_valid_header_name(item.name))
                return std::unexpected(invalid(label + ": invalid HTTP header name"));
            break;
        case ParameterLocation::query:
        case ParameterLocation::cookie:
            break;
        default:
            return std::unexpected(invalid(label + ": unknown parameter location"));
        }
        for (std::size_t j = 0; j < i; ++j) {
            if (same_parameter(item, parameters[j]))
                return std::unexpected(invalid(label + ": duplicate parameter declaration in one layer"));
        }
    }
    return {};
}
std::expected<void, AppError> tags_layer(std::vector<std::string>& tags, std::string_view field) {
    std::vector<std::string> unique;
    for (std::size_t i = 0; i < tags.size(); ++i) {
        const auto& tag = tags[i];
        if (tag.empty() || !clean_text(tag)) return std::unexpected(invalid(
            std::string(field) + '[' + std::to_string(i) + "]: tag must be nonempty UTF-8 without control bytes"));
        if (std::ranges::find(unique, tag) == unique.end()) unique.push_back(tag);
    }
    tags = std::move(unique);
    return {};
}
std::vector<std::string> merge_tags(const std::vector<std::string>& parent,
                                    const std::vector<std::string>& child) {
    auto tags = parent;
    for (const auto& tag : child)
        if (std::ranges::find(tags, tag) == tags.end()) tags.push_back(tag);
    return tags;
}
std::vector<ParameterSpec> merge_parameters(const std::vector<ParameterSpec>& parent,
                                            const std::vector<ParameterSpec>& child) {
    auto parameters = parent;
    for (const auto& item : child) {
        const auto existing = std::ranges::find_if(parameters, [&](const ParameterSpec& current) {
            return same_parameter(current, item);
        });
        if (existing == parameters.end()) parameters.push_back(item);
        else *existing = item;
    }
    return parameters;
}
std::expected<RouteGroupOptions, AppError> normalize(RouteGroupOptions options) {
    if (!options.prefix.empty()) {
        if (auto path = path_parameters(options.prefix, "group.prefix"); !path) return std::unexpected(path.error());
        if (options.prefix == "/") options.prefix.clear();
    }
    if (!clean_text(options.operation_id_prefix))
        return std::unexpected(invalid("group.operation_id_prefix: expected UTF-8 without control bytes"));
    if (auto result = tags_layer(options.tags, "group.tags"); !result) return std::unexpected(result.error());
    if (auto result = parameter_layer(options.parameters, "group.parameters"); !result) return std::unexpected(result.error());
    return options;
}
} // namespace

RouteGroup::RouteGroup(App& app, RouteGroupOptions options) : app_(&app), options_(std::move(options)) {}

std::expected<RouteGroup, AppError> RouteGroup::create(App& app, RouteGroupOptions options) {
    auto normalized = normalize(std::move(options));
    if (!normalized) return std::unexpected(normalized.error());
    return RouteGroup(app, std::move(*normalized));
}

std::expected<RouteGroup, AppError> RouteGroup::group(RouteGroupOptions options) const {
    auto normalized = normalize(std::move(options));
    if (!normalized) return std::unexpected(normalized.error());
    normalized->prefix = compose_path(options_.prefix, normalized->prefix);
    if (!normalized->prefix.empty()) {
        if (auto path = path_parameters(normalized->prefix, "group.prefix"); !path) return std::unexpected(path.error());
    }
    normalized->operation_id_prefix = options_.operation_id_prefix + normalized->operation_id_prefix;
    normalized->tags = merge_tags(options_.tags, normalized->tags);
    normalized->parameters = merge_parameters(options_.parameters, normalized->parameters);
    return RouteGroup(*app_, std::move(*normalized));
}

std::expected<RouteSpec, AppError> RouteGroup::qualify(RouteSpec spec) const {
    if (auto path = path_parameters(spec.path, "route.path"); !path) return std::unexpected(path.error());
    if (spec.operation_id.empty() || !clean_text(spec.operation_id))
        return std::unexpected(invalid("route.operation_id: expected a nonempty UTF-8 operation ID without control bytes"));
    if (auto tags = tags_layer(spec.tags, "route.tags"); !tags) return std::unexpected(tags.error());
    if (auto parameters = parameter_layer(spec.parameters, "route.parameters"); !parameters) return std::unexpected(parameters.error());
    spec.path = compose_path(options_.prefix, spec.path);
    auto path = path_parameters(spec.path, "route.path");
    if (!path) return std::unexpected(path.error());
    spec.operation_id = options_.operation_id_prefix + spec.operation_id;
    spec.tags = merge_tags(options_.tags, spec.tags);
    spec.parameters = merge_parameters(options_.parameters, spec.parameters);
    for (const auto& name : *path) {
        if (std::ranges::none_of(spec.parameters, [&](const ParameterSpec& parameter) {
            return parameter.location == ParameterLocation::path && parameter.name == name;
        })) return std::unexpected(invalid("route.parameters: missing declaration for path parameter '" + name + "'"));
    }
    for (const auto& parameter : spec.parameters) {
        if (parameter.location == ParameterLocation::path && std::ranges::find(*path, parameter.name) == path->end())
            return std::unexpected(invalid("route.parameters: path declaration '" + parameter.name + "' is absent from the qualified path"));
    }
    return spec;
}

std::expected<void, AppError> RouteGroup::add(RouteSpec spec, Handler handler) const {
    auto qualified = qualify(std::move(spec));
    if (!qualified) return std::unexpected(qualified.error());
    return app_->add(std::move(*qualified), std::move(handler));
}

} // namespace cx::api
