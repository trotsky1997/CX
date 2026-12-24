// SPDX-License-Identifier: Apache-2.0
#include "cps_cmake_consumer.hpp"

#include <algorithm>
#include <string_view>

namespace cx::cps {
namespace {

Error export_error(const string& code, const string& message) {
    return {code, message, Path{}};
}

bool letter(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}
bool digit(char c) { return c >= '0' && c <= '9'; }

bool target_part(std::string_view part) {
    if (part.empty() || (!letter(part.front()) && part.front() != '_')) return false;
    return std::all_of(part.begin(), part.end(), [](char c) {
        return letter(c) || digit(c) || c == '_' || c == '.' || c == '+' || c == '-';
    });
}

bool target_name(std::string_view name) {
    const auto sep = name.find("::");
    return sep == name.npos ? target_part(name)
        : target_part(name.substr(0, sep)) && target_part(name.substr(sep + 2));
}

// CMake list properties are subsequently interpreted as lists and may also
// evaluate generator expressions. Reject values that cannot be represented
// faithfully by this deliberately small exporter.
bool literal_value(std::string_view value) {
    if (value.empty()) return false;
    for (unsigned char c : value)
        if (c < 32 || c == 127 || c == ';' || c == '$' || c == '\\') return false;
    // CMake list parsing treats unmatched square brackets specially.
    int depth = 0;
    for (char c : value) {
        if (c == '[') ++depth;
        if (c == ']' && --depth < 0) return false;
    }
    return depth == 0;
}

// Bracket arguments preserve spaces, quotes, and CMake escape characters.
// Choose a delimiter absent from the value, including closing delimiters.
string bracket(const string& value) {
    string equals;
    while (value.find("]" + equals + "]") != string::npos) equals += '=';
    return "[" + equals + "[" + value + "]" + equals + "]";
}

string slash_path(string value) {
    std::replace(value.begin(), value.end(), '\\', '/');
    return value;
}

bool absolute_path(std::string_view value) {
    if (value.empty()) return false;
    if (value[0] == '/') return true;
    return value.size() >= 3 && letter(value[0]) && value[1] == ':' && value[2] == '/';
}

bool dot_segments(std::string_view value) {
    std::size_t start = 0;
    while (start <= value.size()) {
        auto end = value.find('/', start);
        if (end == value.npos) end = value.size();
        const auto part = value.substr(start, end - start);
        if (part == "." || part == "..") return true;
        if (end == value.size()) break;
        start = end + 1;
    }
    return false;
}

bool valid_absolute(const string& value) {
    return absolute_path(value) && literal_value(value) && !dot_segments(value);
}

bool relative_prefix(const string& value) {
    if (!literal_value(value) || absolute_path(value) || value.find(':') != string::npos) return false;
    // Parent segments are useful when the include lives under lib/cmake.
    return true;
}

string feature_name(const string& feature) {
    static const Strings features = {"c_std_90", "c_std_99", "c_std_11", "c_std_17", "c_std_23",
        "cxx_std_98", "cxx_std_11", "cxx_std_14", "cxx_std_17", "cxx_std_20", "cxx_std_23", "cxx_std_26"};
    if (std::find(features.begin(), features.end(), feature) != features.end()) return feature;
    string normalized;
    if (feature.starts_with("cxx")) normalized = "cxx_std_" + feature.substr(3);
    else if (feature.starts_with("c")) normalized = "c_std_" + feature.substr(1);
    if (std::find(features.begin(), features.end(), normalized) != features.end()) return normalized;
    return {};
}

// Relative paths are inserted into a quoted argument with a single intentional
// CMake expansion. All caller-controlled text has already passed literal_value.
string quoted_fragment(const string& value) {
    string out;
    for (char c : value) {
        if (c == '"') out += '\\';
        out += c;
    }
    return out;
}

string path_argument(const string& value, const string& prefix) {
    if (!prefix.empty()) {
        string root = prefix;
        while (root.size() > 1 && root.back() == '/') root.pop_back();
        if (value == root) return "\"${_cx_cps_prefix}\"";
        const string boundary = root.back() == '/' ? root : root + "/";
        if (value.starts_with(boundary))
            return "\"${_cx_cps_prefix}/" + quoted_fragment(value.substr(boundary.size())) + "\"";
    }
    return bracket(value);
}

bool bare_library(const string& value) {
    if (value.empty() || (!letter(value.front()) && !digit(value.front()) && value.front() != '_')) return false;
    return std::all_of(value.begin(), value.end(), [](char c) {
        return letter(c) || digit(c) || c == '_' || c == '+' || c == '.' || c == '-';
    });
}

} // namespace

Result<string> cmake_consumer(const Usage& use, const CMakeConsumerOptions& options) {
    if (!target_name(options.target))
        return std::unexpected(export_error("cmake-target", "Invalid CMake target name"));
    if (!use.module_metadata.empty())
        return std::unexpected(export_error("cmake-module-metadata", "C++ module metadata cannot be exported by this adapter"));
    if (!use.tools.empty())
        return std::unexpected(export_error("cmake-tools", "Tool usage cannot be exported as an interface library"));
    if (!use.embeds.empty())
        return std::unexpected(export_error("cmake-embeds", "Embed search paths are unsupported"));
    if (!use.link_features.empty())
        return std::unexpected(export_error("cmake-link-features", "Link features are unsupported"));
    if (!use.link_languages.empty())
        return std::unexpected(export_error("cmake-link-languages", "Explicit link languages are unsupported"));
    if (!use.runtime_files.empty())
        return std::unexpected(export_error("cmake-runtime-files", "Runtime staging is unsupported"));

    const string prefix = slash_path(options.installation_prefix);
    const string relative = slash_path(options.prefix_from_include);
    if (!prefix.empty() && (!valid_absolute(prefix) || !relative_prefix(relative)))
        return std::unexpected(export_error("cmake-prefix", "Invalid installation prefix or relative prefix location"));

    string output = "# Generated CPS consumer include.\n";
    output += "if(TARGET " + bracket(options.target) + ")\n";
    output += "  message(FATAL_ERROR \"CPS consumer target already exists\")\nendif()\n";
    if (!prefix.empty()) {
        // The helper is scoped to a CMake block to avoid leaking variables.
        output += "block(SCOPE_FOR VARIABLES)\n";
        output += "  get_filename_component(_cx_cps_prefix \"${CMAKE_CURRENT_LIST_DIR}/" +
                  quoted_fragment(relative) + "\" ABSOLUTE)\n";
    }
    output += "  add_library(" + bracket(options.target) + " INTERFACE IMPORTED GLOBAL)\n";

    auto property = [&](const string& name, const string& argument) {
        output += "  set_property(TARGET " + bracket(options.target) + " APPEND PROPERTY " + name + " " + argument + ")\n";
    };
    for (const auto& include : use.includes) {
        const auto value = slash_path(include);
        if (!valid_absolute(value))
            return std::unexpected(export_error("cmake-include", "Include path must be absolute and contain no unsupported characters"));
        property("INTERFACE_INCLUDE_DIRECTORIES", path_argument(value, prefix));
    }
    auto literal_property = [&](const Strings& values, const string& name, const string& code) -> Result<bool> {
        for (const auto& value : values) {
            if (!literal_value(value))
                return std::unexpected(export_error(code, "Value cannot be represented safely in a CMake list"));
            property(name, bracket(value));
        }
        return true;
    };
    auto definitions = literal_property(use.definitions, "INTERFACE_COMPILE_DEFINITIONS", "cmake-definition");
    if (!definitions) return std::unexpected(definitions.error());
    auto compile = literal_property(use.compile_flags, "INTERFACE_COMPILE_OPTIONS", "cmake-compile-flag");
    if (!compile) return std::unexpected(compile.error());
    for (const auto& flag : use.compile_flags)
        if (flag.starts_with("SHELL:") || flag.starts_with("LINKER:"))
            return std::unexpected(export_error("cmake-compile-flag", "CMake option prefixes are unsupported"));
    for (const auto& feature : use.compile_features) {
        auto normalized = feature_name(feature);
        if (normalized.empty())
            return std::unexpected(export_error("cmake-compile-feature", "Unsupported compile feature: " + feature));
        property("INTERFACE_COMPILE_FEATURES", bracket(normalized));
    }
    for (const auto& library : use.link_libraries) {
        const auto value = slash_path(library);
        if (valid_absolute(value)) property("INTERFACE_LINK_LIBRARIES", path_argument(value, prefix));
        else if (bare_library(library)) property("INTERFACE_LINK_LIBRARIES", bracket(library));
        else return std::unexpected(export_error("cmake-library", "Library must be an absolute path or a simple library name"));
    }
    for (const auto& flag : use.link_flags)
        if (flag.starts_with("SHELL:") || flag.starts_with("LINKER:"))
            return std::unexpected(export_error("cmake-link-flag", "CMake option prefixes are unsupported"));
    auto link = literal_property(use.link_flags, "INTERFACE_LINK_OPTIONS", "cmake-link-flag");
    if (!link) return std::unexpected(link.error());
    if (!prefix.empty()) output += "endblock()\n";
    return output;
}

} // namespace cx::cps
