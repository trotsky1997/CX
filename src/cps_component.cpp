// SPDX-License-Identifier: Apache-2.0
#include "cps_values.hpp"

namespace cx::cps {
namespace {

Result<ComponentRef> invalid_reference() {
    return std::unexpected(Error{"cps.invalid-component-reference",
                                 "Malformed CPS component reference", {}});
}

bool valid_name(std::string_view name, bool allow_colon = false) {
    if (name.empty() || name.size() > 4096) return false;
    for (const unsigned char c : name) {
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '-' || c == '_' || (allow_colon && c == ':')))
            return false;
    }
    return true;
}

} // namespace

Result<ComponentRef> parse_component(std::string_view spelling,
                                     std::string_view current_package,
                                     std::string_view current_configuration) {
    if (spelling.empty() || spelling.size() > 12290) return invalid_reference();

    ComponentRef result;
    const auto at = spelling.find('@');
    const auto body = spelling.substr(0, at);
    const auto suffix = at == std::string_view::npos
                            ? std::string_view{}
                            : spelling.substr(at + 1);

    if (at != std::string_view::npos) {
        if (suffix.empty()) return invalid_reference();
        if (suffix.find('@') != std::string_view::npos) {
            if (suffix != "@") return invalid_reference();
            if (current_configuration.empty())
                return std::unexpected(Error{"cps.missing-current-configuration",
                                             "@@ requires a current configuration", {}});
            if (!valid_name(current_configuration, true)) return invalid_reference();
            result.configuration = current_configuration;
            result.same_configuration = true;
        } else {
            if (!valid_name(suffix, true)) return invalid_reference();
            result.configuration = suffix;
        }
    }

    const auto colon = body.find(':');
    if (colon == std::string_view::npos) {
        if (!valid_name(body)) return invalid_reference();
        result.package = body;
    } else {
        const auto package = body.substr(0, colon);
        const auto component = body.substr(colon + 1);
        if (package.empty()) {
            if (current_package.empty())
                return std::unexpected(Error{"cps.missing-current-package",
                                             ":component requires a current package", {}});
            if (!valid_name(current_package)) return invalid_reference();
            result.package = current_package;
        } else {
            if (!valid_name(package)) return invalid_reference();
            result.package = package;
        }
        if (!valid_name(component, true))
            return invalid_reference();
        result.component = component;
    }

    if (body.find('/') != std::string_view::npos) return invalid_reference();
    if (at != std::string_view::npos && result.configuration.find('/') != std::string::npos)
        return invalid_reference();
    return result;
}

} // namespace cx::cps
