// SPDX-License-Identifier: Apache-2.0
#include "openapi_path_parameters.hpp"

#include <map>
#include <stdexcept>
#include <string>
#include <string_view>

namespace cx::api {
namespace {
[[noreturn]] void invalid(std::string_view detail) {
    throw std::invalid_argument("OpenAPI path parameters: " + std::string(detail));
}

bool valid_name(std::string_view name) {
    if (name.empty()) return false;
    const auto first = [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
    };
    if (!first(name.front())) return false;
    for (char c : name.substr(1))
        if (!first(c) && !(c >= '0' && c <= '9')) return false;
    return true;
}
}

std::vector<ParameterSpec> openapi_path_parameters(const RouteSpec& route) {
    if (route.path.empty() || route.path.front() != '/' ||
        route.path.find_first_of("?#") != std::string::npos)
        invalid("invalid route path");

    std::vector<std::string> names;
    if (route.path != "/") {
        std::size_t begin = 1;
        while (begin <= route.path.size()) {
            auto end = route.path.find('/', begin);
            if (end == std::string::npos) end = route.path.size();
            const std::string_view segment(route.path.data() + begin, end - begin);
            if (segment.empty()) invalid("empty path segment");
            if (segment.front() == '{' || segment.back() == '}') {
                if (segment.size() < 3 || segment.front() != '{' || segment.back() != '}')
                    invalid("invalid path parameter segment");
                const auto name = segment.substr(1, segment.size() - 2);
                if (!valid_name(name)) invalid("invalid path parameter name");
                for (const auto& prior : names)
                    if (prior == name) invalid("duplicate path parameter");
                names.emplace_back(name);
            } else if (segment.find_first_of("{}") != std::string_view::npos || segment.front() == ':') {
                invalid("invalid path segment");
            }
            if (end == route.path.size()) break;
            begin = end + 1;
        }
    }

    std::map<std::string, const ParameterSpec*, std::less<>> declared;
    for (const auto& parameter : route.parameters) {
        if (parameter.location != ParameterLocation::path) continue;
        if (parameter.name.empty() || !declared.emplace(parameter.name, &parameter).second)
            invalid("duplicate or empty path ParameterSpec");
    }
    if (declared.size() != names.size()) invalid("path template and path ParameterSpecs do not match");

    std::vector<ParameterSpec> result;
    result.reserve(names.size());
    for (const auto& name : names) {
        const auto found = declared.find(name);
        if (found == declared.end()) invalid("path template and path ParameterSpecs do not match");
        auto parameter = *found->second;
        parameter.required = true;
        result.push_back(std::move(parameter));
    }
    return result;
}

} // namespace cx::api
