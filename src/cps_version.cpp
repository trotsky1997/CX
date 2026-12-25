// SPDX-License-Identifier: Apache-2.0
#include "cps.hpp"

#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

namespace cx::cps {
namespace {

Error version_error(std::string_view code, std::string_view message) {
    return Error{string(code), string(message), Path{}};
}

struct Version {
    std::vector<std::string> components;
};

Result<Version> parse_simple(std::string_view text) {
    if (text.empty()) return std::unexpected(version_error("invalid-version", "version is empty"));

    const auto suffix = text.find_first_of("-+");
    const auto numeric = text.substr(0, suffix);
    if (suffix != std::string_view::npos && suffix + 1 == text.size())
        return std::unexpected(version_error("invalid-version", "version suffix is empty"));

    Version result;
    std::size_t start = 0;
    while (start < numeric.size()) {
        const auto end = numeric.find('.', start);
        const auto stop = end == std::string_view::npos ? numeric.size() : end;
        if (stop == start)
            return std::unexpected(version_error("invalid-version", "version contains an empty component"));
        for (std::size_t i = start; i < stop; ++i) {
            if (!std::isdigit(static_cast<unsigned char>(numeric[i])))
                return std::unexpected(version_error("invalid-version", "version components must be decimal numbers"));
        }
        auto component = std::string(numeric.substr(start, stop - start));
        const auto first = component.find_first_not_of('0');
        component = first == std::string::npos ? "0" : component.substr(first);
        result.components.push_back(std::move(component));
        if (end == std::string_view::npos) break;
        start = end + 1;
        if (start == numeric.size())
            return std::unexpected(version_error("invalid-version", "version contains an empty component"));
    }
    if (result.components.empty())
        return std::unexpected(version_error("invalid-version", "version has no numeric components"));
    return result;
}

int compare_parsed(const Version& lhs, const Version& rhs) {
    const auto count = std::max(lhs.components.size(), rhs.components.size());
    for (std::size_t i = 0; i < count; ++i) {
        const std::string zero = "0";
        const auto& a = i < lhs.components.size() ? lhs.components[i] : zero;
        const auto& b = i < rhs.components.size() ? rhs.components[i] : zero;
        if (a.size() != b.size()) return a.size() < b.size() ? -1 : 1;
        if (a != b) return a < b ? -1 : 1;
    }
    return 0;
}

bool simple_schema(std::string_view schema) {
    return schema.empty() || schema == "simple" || schema == "semver";
}

} // namespace

Result<int> compare_version(std::string_view lhs, std::string_view rhs, std::string_view schema) {
    if (!simple_schema(schema))
        return std::unexpected(version_error("unsupported-version-schema",
            schema == "custom" ? "custom version schemas support equality only" : "version schema ordering is unsupported"));
    auto a = parse_simple(lhs);
    if (!a) return std::unexpected(a.error());
    auto b = parse_simple(rhs);
    if (!b) return std::unexpected(b.error());
    return compare_parsed(*a, *b);
}

Result<bool> version_matches(const Package& package, std::string_view requested, bool exact) {
    const auto& schema = package.version_schema;
    if (package.version.empty()) return requested.empty();
    if (requested.empty()) return true;

    if (schema == "custom") {
        if (!exact)
            return std::unexpected(version_error("unsupported-version-schema",
                "custom version schemas support equality requests only"));
        return requested == package.version;
    }
    if (!simple_schema(schema))
        return std::unexpected(version_error("unsupported-version-schema", "version schema ordering is unsupported"));

    auto package_version = parse_simple(package.version);
    if (!package_version) return std::unexpected(package_version.error());
    auto wanted = parse_simple(requested);
    if (!wanted) return std::unexpected(wanted.error());
    const int package_order = compare_parsed(*wanted, *package_version);
    if (exact) return package_order == 0;
    const auto& compatibility = package.compat_version.empty() ? package.version : package.compat_version;
    auto compatible = parse_simple(compatibility);
    if (!compatible) {
        auto diagnostic = compatible.error();
        diagnostic.source = package.descriptor;
        return std::unexpected(std::move(diagnostic));
    }
    if (compare_parsed(*compatible, *package_version) > 0)
        return std::unexpected(Error{"invalid-compat-version", "CPS compatibility version exceeds the declared package version", package.descriptor});
    return package_order <= 0 && compare_parsed(*wanted, *compatible) >= 0;
}

} // namespace cx::cps
