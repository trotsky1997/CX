// SPDX-License-Identifier: Apache-2.0
#include "cps_pkgconfig_export.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace cx::cps {
namespace {

using FsPath = std::filesystem::path;

Error failure(string code, string message) {
    return Error{std::move(code), std::move(message), {}};
}

bool contains_newline(std::string_view value) {
    return value.find('\n') != std::string_view::npos ||
           value.find('\r') != std::string_view::npos;
}

string escape_value(std::string_view value) {
    string result;
    result.reserve(value.size());
    for (char ch : value) {
        if (ch == '\\' || ch == ' ') result.push_back('\\');
        result.push_back(ch);
    }
    return result;
}

string normalize_separators(string value) {
    std::replace(value.begin(), value.end(), '\\', '/');
    return value;
}

bool path_is_absolute(std::string_view value) {
    if (value.empty()) return false;
    return FsPath(string(value)).is_absolute();
}

bool path_beneath(const FsPath& path, const FsPath& prefix, FsPath& relative) {
    const FsPath normalized_path = path.lexically_normal();
    const FsPath normalized_prefix = prefix.lexically_normal();
    auto path_it = normalized_path.begin();
    auto prefix_it = normalized_prefix.begin();
    for (; prefix_it != normalized_prefix.end(); ++prefix_it, ++path_it) {
        if (path_it == normalized_path.end() || *path_it != *prefix_it) return false;
    }
    relative.clear();
    for (; path_it != normalized_path.end(); ++path_it) relative /= *path_it;
    return true;
}

string format_path(std::string_view spelling, const PkgConfigExportOptions& options) {
    FsPath path{string(spelling)};
    string rendered;
    if (!options.installation_prefix.empty() && path.is_absolute()) {
        FsPath relative;
        if (path_beneath(path, FsPath(options.installation_prefix), relative)) {
            string from_pc = options.prefix_from_pcfile.empty() ? "." : options.prefix_from_pcfile;
            from_pc = normalize_separators(from_pc);
            string suffix = normalize_separators(relative.generic_string());
            rendered = "${prefix}";
            if (!suffix.empty() && suffix != ".") {
                if (suffix.front() != '/') rendered += "/";
                rendered += suffix;
            }
        } else {
            rendered = normalize_separators(path.lexically_normal().string());
        }
    } else {
        rendered = normalize_separators(path.lexically_normal().string());
    }
    return escape_value(rendered);
}

bool has_whitespace(std::string_view value) {
    return std::any_of(value.begin(), value.end(), [](unsigned char ch) {
        return std::isspace(ch) != 0;
    });
}

string compile_tokens(const Usage& usage, const PkgConfigExportOptions& options) {
    Strings tokens;
    for (const auto& include : usage.includes) {
        tokens.push_back("-I" + format_path(include, options));
    }
    for (const auto& definition : usage.definitions) {
        tokens.push_back("-D" + escape_value(definition));
    }
    for (const auto& flag : usage.compile_flags) tokens.push_back(escape_value(flag));
    for (const auto& feature : usage.compile_features) tokens.push_back(escape_value(feature));
    string result;
    for (const auto& token : tokens) {
        if (!result.empty()) result += " ";
        result += token;
    }
    return result;
}

string library_token(std::string_view library, const PkgConfigExportOptions& options) {
    if (library.empty()) return {};
    if (library.front() == '-') return escape_value(library);
    if (path_is_absolute(library) || library.find('/') != std::string_view::npos ||
        library.find('\\') != std::string_view::npos) {
        return escape_value(format_path(library, options));
    }
    return "-l" + escape_value(library);
}

string link_tokens(const Usage& usage, const PkgConfigExportOptions& options) {
    Strings tokens;
    for (const auto& library : usage.link_libraries) {
        string token = library_token(library, options);
        if (!token.empty()) tokens.push_back(std::move(token));
    }
    for (const auto& flag : usage.link_flags) tokens.push_back(escape_value(flag));
    for (const auto& feature : usage.link_features) tokens.push_back(escape_value(feature));
    string result;
    for (const auto& token : tokens) {
        if (!result.empty()) result += " ";
        result += token;
    }
    return result;
}

bool valid_metadata(std::string_view value) {
    return !value.empty() && !contains_newline(value);
}

} // namespace

Result<string> pkgconfig_export(const Usage& public_usage,
                                const Usage& private_usage,
                                const PkgConfigExportOptions& options) {
    if (!valid_metadata(options.name))
        return std::unexpected(failure("pkgconfig.invalid_name", "pkg-config name must be nonempty and contain no line breaks"));
    if (!valid_metadata(options.version))
        return std::unexpected(failure("pkgconfig.invalid_version", "pkg-config version must be nonempty and contain no line breaks"));
    if (contains_newline(options.description) || contains_newline(options.url))
        return std::unexpected(failure("pkgconfig.invalid_metadata", "pkg-config metadata must not contain line breaks"));
    if (options.installation_prefix.empty() && options.prefix_from_pcfile != ".")
        return std::unexpected(failure("pkgconfig.prefix_without_installation", "prefix_from_pcfile requires installation_prefix"));

    const auto valid_tokens = [](const Usage& usage) {
        const auto clean = [](const Strings& values) {
            return std::all_of(values.begin(), values.end(), [](const string& value) {
                return !value.empty() && !contains_newline(value);
            });
        };
        return clean(usage.includes) && clean(usage.definitions) &&
               clean(usage.compile_flags) && clean(usage.compile_features) &&
               clean(usage.link_libraries) && clean(usage.link_flags) &&
               clean(usage.link_features);
    };
    if (!valid_tokens(public_usage) || !valid_tokens(private_usage))
        return std::unexpected(failure("pkgconfig.invalid_usage", "usage tokens must be nonempty and contain no line breaks"));

    string output;
    if (!options.installation_prefix.empty()) {
        string relative = normalize_separators(options.prefix_from_pcfile.empty()
                                                    ? "."
                                                    : options.prefix_from_pcfile);
        if (contains_newline(relative))
            return std::unexpected(failure("pkgconfig.invalid_prefix_path", "prefix path must not contain line breaks"));
        output += "prefix=${pcfiledir}";
        if (relative != ".") {
            if (!relative.empty() && relative.front() != '/') output += "/";
            output += escape_value(relative);
        }
        output += "\n";
    }
    output += "Name: " + escape_value(options.name) + "\n";
    output += "Description: " + escape_value(options.description) + "\n";
    if (!options.url.empty()) output += "URL: " + escape_value(options.url) + "\n";
    output += "Version: " + escape_value(options.version) + "\n";
    output += "Cflags:";
    string cflags = compile_tokens(public_usage, options);
    if (!cflags.empty()) output += " " + cflags;
    output += "\nLibs:";
    string libs = link_tokens(public_usage, options);
    if (!libs.empty()) output += " " + libs;
    output += "\n";
    string private_libs = link_tokens(private_usage, options);
    if (!private_libs.empty()) output += "Libs.private: " + private_libs + "\n";
    return output;
}

} // namespace cx::cps
