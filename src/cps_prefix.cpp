// SPDX-License-Identifier: Apache-2.0
#include "cps.hpp"

#include <algorithm>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

namespace cx::cps {
namespace {
namespace fs = std::filesystem;

Error path_error(const Path& source, const char* code, const std::string& message) {
    return Error{code, message, source};
}

std::string path_text(const Path& path) {
    return path.string();
}

fs::path lexical_absolute(const Path& value, const Path& base) {
    fs::path path(value);
    if (path.is_relative()) path = fs::path(base) / path;
    return path.lexically_normal();
}

bool equal_component(const fs::path& lhs, const fs::path& rhs) {
#ifdef _WIN32
    auto a = lhs.native();
    auto b = rhs.native();
    if (a.size() != b.size()) return false;
    return std::equal(a.begin(), a.end(), b.begin(), [](wchar_t x, wchar_t y) {
        return std::towlower(x) == std::towlower(y);
    });
#else
    return lhs == rhs;
#endif
}

bool component_suffix(const fs::path& full, const fs::path& suffix) {
    auto a = full.end();
    auto b = suffix.end();
    while (b != suffix.begin()) {
        if (a == full.begin()) return false;
        --a;
        --b;
        if (!equal_component(*a, *b)) return false;
    }
    return true;
}

fs::path parent_components(const fs::path& descriptor) {
    return descriptor.parent_path().lexically_normal();
}

bool valid_prefix(const Json& value) {
    return value.is_string() && !value.get<std::string>().empty();
}

} // namespace

Result<Path> package_prefix(const Path& descriptor, const Json& package) {
    const Path source = descriptor;
    if (!package.is_object())
        return std::unexpected(path_error(source, "invalid-package", "package descriptor must be an object"));

    const auto base = lexical_absolute(descriptor, fs::current_path());
    const auto descriptor_dir = parent_components(base);
    const bool absolute=package.contains("prefix")&&!package.at("prefix").is_null();
    const bool portable=package.contains("cps_path")&&!package.at("cps_path").is_null();
    if(absolute==portable)return std::unexpected(path_error(source,"invalid-prefix","exactly one of prefix and cps_path is required"));
    const Json* declared=&package.at(absolute?"prefix":"cps_path");
    if (declared && valid_prefix(*declared)) {
        const std::string spelling = declared->get<std::string>();
        if(spelling.find('\0')!=std::string::npos||spelling.find("://")!=std::string::npos||
            spelling.starts_with("//")||spelling.find('\\')!=std::string::npos||
            (spelling.starts_with("@prefix@")!=portable))
            return std::unexpected(path_error(source,"invalid-prefix","prefix coordinate has invalid local spelling"));
        if (portable) {
            if (spelling.size() > 8 && spelling[8] != '/')
                return std::unexpected(path_error(source, "invalid-prefix", "@prefix@ must be followed by '/' or end of path"));
            fs::path suffix = spelling.size() == 8 ? fs::path{} : fs::path(spelling.substr(9));
            if (suffix.is_absolute() || suffix.has_root_name())
                return std::unexpected(path_error(source, "invalid-prefix", "prefix suffix must be relative"));
            for(const auto& segment:suffix)if(segment==".."||segment==".")return std::unexpected(path_error(source,"invalid-prefix","prefix suffix must not contain dot segments"));
            suffix = suffix.lexically_normal();
            if (suffix == "." || suffix.empty()) suffix.clear();
            if (suffix != fs::path{} && *suffix.begin() == "..")
                return std::unexpected(path_error(source, "invalid-prefix", "prefix suffix escapes the descriptor directory"));
            if (!component_suffix(descriptor_dir, suffix))
                return std::unexpected(path_error(source, "prefix-mismatch", "descriptor parent does not end with the declared cps_path suffix"));
            auto prefix = descriptor_dir;
            for (auto it = suffix.begin(); it != suffix.end(); ++it) prefix = prefix.parent_path();
            return Path(prefix.lexically_normal());
        }
        fs::path prefix(spelling);
        for(const auto& segment:prefix.relative_path())if(segment==".."||segment==".")return std::unexpected(path_error(source,"invalid-prefix","prefix must not contain dot segments"));
        if (prefix.is_relative())
            return std::unexpected(path_error(source, "invalid-prefix", "non-relocatable package prefix must be absolute"));
        return Path(prefix.lexically_normal());
    }

    return std::unexpected(path_error(source,"invalid-prefix","prefix coordinate must be a nonempty string"));
}

Result<Path> expand_path(const Package& package, std::string_view spelling) {
    const Path source = package.descriptor;
    if (spelling.empty())
        return std::unexpected(path_error(source, "invalid-path", "path spelling must not be empty"));

    std::string value(spelling);
    fs::path result;
    if (value.rfind("@prefix@", 0) == 0) {
        if (value.size() > 8 && value[8] != '/')
            return std::unexpected(path_error(source, "invalid-path", "@prefix@ must be followed by '/' or end of path"));
        const std::string tail = value.size() == 8 ? std::string{} : value.substr(9);
        fs::path suffix(tail);
        if (suffix.is_absolute() || suffix.has_root_name())
            return std::unexpected(path_error(source, "invalid-path", "prefix path suffix must be relative"));
        suffix = suffix.lexically_normal();
        if (suffix != fs::path{} && *suffix.begin() == "..")
            return std::unexpected(path_error(source, "invalid-path", "prefix path suffix escapes the package prefix"));
        result = fs::path(package.prefix) / suffix;
    } else {
        fs::path relative(value);
        result = relative.is_absolute() ? relative : fs::path(package.descriptor).parent_path() / relative;
    }
    return Path(result.lexically_normal());
}

} // namespace cx::cps
