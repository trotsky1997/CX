// SPDX-License-Identifier: Apache-2.0
#include "cps_relocatable_install_paths.hpp"

#include <filesystem>
#include <utility>
#ifdef _WIN32
#include <algorithm>
#include <cwctype>
#endif
#include <string>
#include <system_error>

namespace cx::cps {
namespace {
namespace fs = std::filesystem;

Error make_error(const Path& source, const char* code, const std::string& message) {
    return Error{code, message, source};
}

fs::path lexical_absolute(const Path& value) {
    fs::path result(value);
    if (result.is_relative()) result = fs::absolute(result);
    return result.lexically_normal();
}

bool same_component(const fs::path& lhs, const fs::path& rhs) {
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

bool contained(const fs::path& root, const fs::path& value) {
    auto r = root.begin();
    auto v = value.begin();
    for (; r != root.end(); ++r, ++v) {
        if (v == value.end() || !same_component(*r, *v)) return false;
    }
    return true;
}

Result<string> relocate_one(const Path& prefix, const string& spelling, const Path& source) {
    if (spelling.empty()) return spelling;
    fs::path path(spelling);
    if (!path.is_absolute() && !path.has_root_name()) return spelling;
    return prefix_relative_path(prefix, Path(path), source);
}

Result<void> relocate_list(const Path& prefix, Strings& values, const Path& source) {
    for (auto& value : values) {
        auto relocated = relocate_one(prefix, value, source);
        if (!relocated) return std::unexpected(relocated.error());
        value = std::move(*relocated);
    }
    return {};
}
} // namespace

Result<string> prefix_relative_path(const Path& prefix, const Path& installed,
                                    const Path& source) {
    if (prefix.empty() || installed.empty())
        return std::unexpected(make_error(source, "invalid-path", "prefix and installed path must not be empty"));

    const fs::path root = lexical_absolute(prefix);
    const fs::path file = lexical_absolute(installed);
    if (!contained(root, file))
        return std::unexpected(make_error(source, "path-outside-prefix", "installed path is outside the installation prefix"));

    fs::path relative;
    auto it = file.begin();
    for (auto root_it = root.begin(); root_it != root.end(); ++root_it, ++it) {}
    for (; it != file.end(); ++it) relative /= *it;
    std::string tail = relative.generic_string();
    if (tail.empty() || tail == ".") return string("@prefix@");
    return string("@prefix@/") + tail;
}

Result<Usage> relocatable_usage(const Path& prefix, const Usage& usage,
                                const Path& source) {
    Usage result = usage;
    // Only fields that name filesystem paths are relocated. Compiler and linker
    // options, names, features, and language identifiers retain their meaning.
    for (auto* values : {&result.includes, &result.embeds, &result.runtime_files,
                         &result.tools, &result.module_metadata, &result.link_libraries}) {
        auto status = relocate_list(prefix, *values, source);
        if (!status) return std::unexpected(status.error());
    }
    return result;
}

} // namespace cx::cps
