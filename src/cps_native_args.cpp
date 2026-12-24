// SPDX-License-Identifier: Apache-2.0
#include "cps.hpp"

#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>

namespace cx::cps {
namespace {

Error argument_error(std::string message) {
    return {"native_arguments", std::move(message), Path{}};
}

bool bad_text(std::string_view value) {
    return value.find('\0') != std::string_view::npos ||
           value.find('\r') != std::string_view::npos ||
           value.find('\n') != std::string_view::npos;
}

bool is_path_like(std::string_view value) {
    return value.find('/') != std::string_view::npos ||
           value.find('\\') != std::string_view::npos ||
           (value.size() > 1 && value[1] == ':');
}

std::string feature_flag(std::string_view feature, std::string_view backend) {
    // These spellings have direct, well-defined equivalents on the named
    // driver families. Unknown features are rejected by the caller.
    if (feature == "cxx_std_11" || feature == "cxx11") return backend == "msvc" ? "/std:c++14" : "-std=c++11";
    if (feature == "cxx_std_14" || feature == "cxx14") return backend == "msvc" ? "/std:c++14" : "-std=c++14";
    if (feature == "cxx_std_17" || feature == "cxx17") return backend == "msvc" ? "/std:c++17" : "-std=c++17";
    if (feature == "cxx_std_20" || feature == "cxx20") return backend == "msvc" ? "/std:c++20" : "-std=c++20";
    if (feature == "cxx_std_23" || feature == "cxx23") return backend == "msvc" ? "/std:c++latest" : "-std=c++23";
    if (feature == "c_std_11" || feature == "c11") return backend == "msvc" ? "/std:c11" : "-std=c11";
    if (feature == "c_std_17" || feature == "c17") return backend == "msvc" ? "/std:c17" : "-std=c17";
    if (feature == "c_std_23" || feature == "c23") return backend == "msvc" ? "/std:c23" : "-std=c23";
    return {};
}

} // namespace

Result<Json> native_arguments(const Usage& usage, const string& backend) {
    const bool msvc = backend == "msvc";
    if (!msvc && backend != "cxc" && backend != "gnu" && backend != "clang")
        return std::unexpected(argument_error("unsupported backend: " + backend));

    Json compile = Json::array();
    Json link = Json::array();
    Json runtime = Json::array();
    Json tools = Json::array();
    auto append_checked = [](Json& out, const string& value, std::string_view what) -> bool {
        if (bad_text(value)) return false;
        out.push_back(value);
        return true;
    };

    for (const auto& value : usage.includes) {
        if (value.empty() || bad_text(value)) return std::unexpected(argument_error("invalid include path"));
        compile.push_back(msvc ? "/I" + value : "-I" + value);
    }
    for (const auto& value : usage.definitions) {
        if (value.empty() || bad_text(value)) return std::unexpected(argument_error("invalid definition"));
        compile.push_back((msvc ? "/D" : "-D") + value);
    }
    for (const auto& value : usage.embeds) {
        if (value.empty() || bad_text(value)) return std::unexpected(argument_error("invalid embed path"));
        if (msvc) return std::unexpected(argument_error("MSVC embed search paths are not supported by this adapter"));
        compile.push_back("-fembed-dir=" + value);
    }
    for (const auto& feature : usage.compile_features) {
        auto flag = feature_flag(feature, backend);
        if (flag.empty()) return std::unexpected(argument_error("unsupported compile feature: " + feature));
        compile.push_back(std::move(flag));
    }
    for (const auto& feature : usage.link_features)
        return std::unexpected(argument_error("unsupported link feature: " + feature));
    for (const auto& language : usage.link_languages) {
        if (language != "c" && language != "cpp" && language != "c++")
            return std::unexpected(argument_error("unsupported link language: " + language));
        // A link language is metadata; selecting a driver language implicitly
        // would change the caller's chosen link command.
    }
    for (const auto& flag : usage.compile_flags) {
        if (!append_checked(compile, flag, "compile flag")) return std::unexpected(argument_error("invalid compile flag"));
    }
    for (const auto& library : usage.link_libraries) {
        if (library.empty() || bad_text(library)) return std::unexpected(argument_error("invalid link library"));
        // Keep every library as one argv element, including absolute paths and
        // paths containing spaces. Bare names use the driver's library form.
        if (is_path_like(library)) link.push_back(library);
        else link.push_back(msvc ? library + ".lib" : "-l" + library);
    }
    for (const auto& flag : usage.link_flags) {
        if (!append_checked(link, flag, "link flag")) return std::unexpected(argument_error("invalid link flag"));
    }
    for (const auto& file : usage.runtime_files) {
        if (file.empty() || bad_text(file)) return std::unexpected(argument_error("invalid runtime file"));
        runtime.push_back(file);
    }
    for (const auto& tool : usage.tools) {
        if (tool.empty() || bad_text(tool)) return std::unexpected(argument_error("invalid tool path"));
        tools.push_back(tool);
    }
    for (const auto& metadata : usage.module_metadata)
        if (bad_text(metadata)) return std::unexpected(argument_error("invalid module metadata"));

    Json result = {{"backend", backend}, {"compile", std::move(compile)},
                   {"link", std::move(link)}, {"runtimeFiles", std::move(runtime)},
                   {"tools", std::move(tools)}, {"moduleMetadata", usage.module_metadata}};
    if (!usage.link_languages.empty()) result["linkLanguages"] = usage.link_languages;
    return result;
}

} // namespace cx::cps
