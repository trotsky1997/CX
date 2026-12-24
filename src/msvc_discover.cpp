// SPDX-License-Identifier: Apache-2.0
#include "msvc_backend.hpp"
#include <sstream>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <set>
#include <string>
#include <system_error>
#include <vector>

namespace cx::msvc {
namespace {

using Components = std::vector<unsigned long long>;

std::optional<Components> version_components(const std::string& value) {
    Components result;
    std::size_t start = 0;
    while (start < value.size()) {
        const auto end = value.find('.', start);
        const auto stop = end == std::string::npos ? value.size() : end;
        if (stop == start) return std::nullopt;
        unsigned long long component = 0;
        for (std::size_t i = start; i < stop; ++i) {
            const unsigned char ch = static_cast<unsigned char>(value[i]);
            if (!std::isdigit(ch)) return std::nullopt;
            const unsigned digit = static_cast<unsigned>(ch - '0');
            if (component > (static_cast<unsigned long long>(-1) - digit) / 10) return std::nullopt;
            component = component * 10 + digit;
        }
        result.push_back(component);
        if (end == std::string::npos) break;
        start = end + 1;
    }
    if (result.empty()) return std::nullopt;
    return result;
}

bool version_less(const std::string& left, const std::string& right) {
    const auto a = version_components(left);
    const auto b = version_components(right);
    if (a && b) {
        const std::size_t count = std::max(a->size(), b->size());
        for (std::size_t i = 0; i < count; ++i) {
            const auto av = i < a->size() ? (*a)[i] : 0;
            const auto bv = i < b->size() ? (*b)[i] : 0;
            if (av != bv) return av < bv;
        }
        return left < right;
    }
    if (a.has_value() != b.has_value()) return !a.has_value();
    return left < right;
}

std::string env_value(const char* name) {
    const char* value = std::getenv(name);
    return value == nullptr ? std::string{} : std::string(value);
}

bool directory_exists(const Path& p) {
    std::error_code ec;
    const bool result = fs::is_directory(p, ec);
    return !ec && result;
}

bool file_exists(const Path& p) {
    std::error_code ec;
    const bool result = fs::is_regular_file(p, ec);
    return !ec && result;
}

std::vector<Path> child_directories(const Path& parent) {
    std::vector<Path> result;
    std::error_code ec;
    fs::directory_iterator it(parent, fs::directory_options::skip_permission_denied, ec), end;
    if (ec) return result;
    for (; it != end; it.increment(ec)) {
        if (ec) {
            ec.clear();
            continue;
        }
        std::error_code type_ec;
        if (it->is_directory(type_ec) && !type_ec) result.push_back(it->path());
    }
    return result;
}

std::vector<Path> ordered_directories(const Path& parent) {
    auto dirs = child_directories(parent);
    std::sort(dirs.begin(), dirs.end(), [](const Path& a, const Path& b) {
        const auto av = a.filename().string();
        const auto bv = b.filename().string();
        if (av == bv) return a.generic_string() < b.generic_string();
        return version_less(av, bv);
    });
    return dirs;
}

Path absolute_normal(const Path& p) {
    std::error_code ec;
    Path a = fs::absolute(p, ec);
    if (ec) return p.lexically_normal();
    return a.lexically_normal();
}

std::string path_string(const Path& p) {
    return u8(absolute_normal(p));
}

std::optional<Path> request_path(const Json& request, const char* key) {
    auto it = request.find(key);
    if (it == request.end() || it->is_null()) return std::nullopt;
    if (!it->is_string()) fail("invalid_request", std::string(key) + " must be a path string");
    const std::string value = it->get<std::string>();
    if (value.empty()) fail("invalid_request", std::string(key) + " must not be empty");
    return path(value);
}

std::optional<std::string> request_string(const Json& request, const char* key) {
    auto it = request.find(key);
    if (it == request.end() || it->is_null()) return std::nullopt;
    if (!it->is_string()) fail("invalid_request", std::string(key) + " must be a string");
    return it->get<std::string>();
}

std::optional<std::string> select_version(const Path& parent, const std::optional<std::string>& requested,
                                          const std::string& error_code, const std::string& label) {
    if (!directory_exists(parent)) fail(error_code, label + " directory does not exist: " + path_string(parent));
    auto dirs = ordered_directories(parent);
    if (requested) {
        const Path exact = parent / path(*requested);
        if (directory_exists(exact)) return *requested;
        fail(error_code, "requested " + label + " version " + *requested + " was not found under " + path_string(parent));
    }
    if (dirs.empty()) fail(error_code, "no " + label + " versions found under " + path_string(parent));
    return dirs.back().filename().string();
}

std::optional<Path> find_toolset_root(const Path& root, const Json& request) {
    if (auto explicit_root = request_path(request, "toolsetRoot")) return *explicit_root;
    if (auto install = request_path(request, "installationRoot")) return *install / "VC" / "Tools" / "MSVC";
    if (auto env_root = request_path(Json{{"value", env_value("VCToolsInstallDir")}}, "value")) return *env_root;
    if (!root.empty()) {
        if (directory_exists(root / "VC" / "Tools" / "MSVC")) return root / "VC" / "Tools" / "MSVC";
        if (directory_exists(root)) return root;
    }
    const auto vsinstall = env_value("VSINSTALLDIR");
    if (!vsinstall.empty()) return path(vsinstall) / "VC" / "Tools" / "MSVC";
    std::vector<Path> candidates;
    for (const char* var : {"ProgramFiles", "ProgramFiles(x86)"}) {
        const auto base = env_value(var);
        if (base.empty()) continue;
        const Path vsroot = path(base) / "Microsoft Visual Studio";
        for (const Path& edition : child_directories(vsroot)) {
            for (const Path& year : child_directories(edition)) candidates.push_back(year / "VC" / "Tools" / "MSVC");
        }
    }
    std::sort(candidates.begin(), candidates.end(), [](const Path& a, const Path& b) { return a.generic_string() < b.generic_string(); });
    for (auto it = candidates.rbegin(); it != candidates.rend(); ++it) if (directory_exists(*it)) return *it;
    return std::nullopt;
}

std::optional<Path> find_sdk_root(const Json& request) {
    if (auto p = request_path(request, "sdkRoot")) return *p;
    const auto env = env_value("WindowsSdkDir");
    if (!env.empty()) return path(env);
    const auto pf = env_value("ProgramFiles(x86)");
    if (!pf.empty()) return path(pf) / "Windows Kits" / "10";
    const auto pfn = env_value("ProgramFiles");
    if (!pfn.empty()) return path(pfn) / "Windows Kits" / "10";
    return std::nullopt;
}

std::string require_tool(const Path& dir, const char* name) {
    Path p = dir / (std::string(name) + ".exe");
    if (!file_exists(p)) fail("missing_tool", std::string("required MSVC tool was not found: ") + path_string(p));
    return path_string(p);
}

std::string join_paths(const std::vector<Path>& dirs) {
    std::string out;
    for (const auto& p : dirs) {
        if (!out.empty()) out.push_back(';');
        out += path_string(p);
    }
    return out;
}

} // namespace

Json discover(const Path& root, const Json& request) {
    if (!request.is_object()) fail("invalid_request", "MSVC discovery request must be an object");
    const auto host_req = request_string(request, "host").value_or("x64");
    const auto target = request_string(request, "target").value_or("x64");
    const std::set<std::string> hosts{"x64", "x86", "arm64"};
    const std::set<std::string> targets{"x64", "x86", "arm64"};
    if (!hosts.contains(host_req)) fail("unsupported_host", "host must be x64, x86, or arm64");
    if (!targets.contains(target)) fail("unsupported_target", "target must be x64, x86, or arm64");
    const auto toolset_root_opt = find_toolset_root(root, request);
    if (!toolset_root_opt) fail("missing_toolset_root", "could not locate an MSVC toolset root");
    const Path toolset_root = *toolset_root_opt;
    const auto toolset_version = select_version(toolset_root, request_string(request, "toolsetVersion"), "missing_toolset", "toolset");
    const Path toolset = toolset_root / path(*toolset_version);
    const Path bin = toolset / "bin" / ("Host" + host_req) / target;
    const auto cl = require_tool(bin, "cl");
    const auto link = require_tool(bin, "link");
    const auto lib = require_tool(bin, "lib");

    const auto sdk_root_opt = find_sdk_root(request);
    if (!sdk_root_opt) fail("missing_sdk_root", "could not locate a Windows SDK root");
    const Path sdk_root = *sdk_root_opt;
    const auto sdk_version = select_version(sdk_root / "Include", request_string(request, "sdkVersion"), "missing_sdk", "SDK");
    const Path sdk_inc = sdk_root / "Include" / path(*sdk_version);
    const Path sdk_lib = sdk_root / "Lib" / path(*sdk_version);
    std::vector<Path> includes{toolset / "include"};
    std::vector<Path> libraries{toolset / "lib" / path(target)};
    for (const char* component : {"ucrt", "shared", "um", "winrt", "cppwinrt"}) {
        const Path p = sdk_inc / component;
        if (directory_exists(p)) includes.push_back(p);
        else if (std::string(component) != "cppwinrt") fail("missing_sdk", "required SDK include directory missing: " + path_string(p));
    }
    for (const char* component : {"ucrt", "um"}) {
        const Path p = sdk_lib / component / path(target);
        if (!directory_exists(p)) fail("missing_sdk", "required SDK library directory missing: " + path_string(p));
        libraries.push_back(p);
    }
    if (!directory_exists(includes.front())) fail("missing_toolset", "MSVC include directory missing: " + path_string(includes.front()));
    if (!directory_exists(libraries.front())) fail("missing_toolset", "MSVC target library directory missing: " + path_string(libraries.front()));

    Path sdk_bin = sdk_root / "bin" / path(*sdk_version) / host_req;
    if (!directory_exists(sdk_bin)) {
        const Path fallback = sdk_root / "bin" / path(*sdk_version) / "x64";
        if (directory_exists(fallback)) sdk_bin = fallback;
        else fail("missing_sdk", "SDK host tools directory missing: " + path_string(sdk_bin));
    }
    Json tools{{"cl", cl}, {"link", link}, {"lib", lib}};
    const Path rc_path = sdk_bin / "rc.exe";
    const Path mt_path = sdk_bin / "mt.exe";
    if (file_exists(rc_path)) tools["rc"] = path_string(rc_path);
    if (file_exists(mt_path)) tools["mt"] = path_string(mt_path);
    const std::string inherit_path = request_string(request, "inheritPath").value_or(env_value("PATH"));
    const std::string vc_bin = path_string(bin);
    const std::string windows_bin = path_string(sdk_bin);
    std::string child_path = vc_bin + ";" + windows_bin;
    if (!inherit_path.empty()) child_path += ";" + inherit_path;
    std::string include_value = join_paths(includes);
    std::string lib_value = join_paths(libraries);
    Json environment{{"PATH", child_path}, {"INCLUDE", include_value}, {"LIB", lib_value}, {"LIBPATH", lib_value}};
    if (auto existing = request.find("environment"); existing != request.end() && existing->is_object()) {
        for (auto it = existing->begin(); it != existing->end(); ++it) {
            if (it.value().is_string() && it.key() != "PATH" && it.key() != "INCLUDE" && it.key() != "LIB" && it.key() != "LIBPATH") environment[it.key()] = it.value();
        }
    }
    bool preview = false;
    if (auto cap = request.find("cxx23Preview"); cap != request.end()) {
        if (!cap->is_boolean()) fail("invalid_request", "cxx23Preview must be boolean when supplied");
        preview = cap->get<bool>();
    }
    int major = 0, minor = 0;
    char separator = 0;
    std::istringstream version_text(*toolset_version);
    version_text >> major >> separator >> minor;
    bool dependencies = separator == '.' && (major > 14 || (major == 14 && minor >= 27));
    if (const auto cap = request.find("sourceDependencies"); cap != request.end()) {
        if (!cap->is_boolean()) fail("invalid_request", "sourceDependencies must be boolean");
        dependencies = cap->get<bool>();
    }
    Json include_paths = Json::array(), library_paths = Json::array();
    for (const auto &include : includes) include_paths.push_back(path_string(include));
    for (const auto &library : libraries) library_paths.push_back(path_string(library));
    return Json{{"format", "cx-msvc-toolchain/1"}, {"family", "msvc"}, {"host", host_req}, {"target", target},
                {"toolsetVersion", *toolset_version}, {"sdkVersion", *sdk_version}, {"tools", tools},
                {"includeDirectories", include_paths}, {"libraryDirectories", library_paths}, {"environment", environment},
                {"capabilities", Json{{"cxx23Preview", preview}, {"sourceDependencies", dependencies}}}};
}

} // namespace cx::msvc
