// SPDX-License-Identifier: Apache-2.0
#include "registry_build.hpp"
#include "cmake_frontend.hpp"
#include "vendor.hpp"
#include <algorithm>

namespace cx {
namespace {
using migration::Location;
using migration::Target;
using migration::Usage;

void thread_flags(Json &out, const Strings &flags, const string &key, const Location &at) {
    for (auto &flag : flags) {
        if (flag != "-pthread")
            at.error("source adapters cannot transfer " + flag, "option");
        out[key] = true;
    }
}

Json requirements(const Usage &usage, const Location &at) {
    Strings inc = usage.includes;
    for (const auto &rel : usage.system)
        migration::unique_add(inc, rel);
    Json result = {{"includes", inc}, {"defines", usage.defines}};
    thread_flags(result, usage.flags, "threads", at);
    return result;
}

Json library_interface(const Target &lib, const Target &api, int dialect) {
    const auto &at = lib.origin;
    if (lib.cpp > dialect || api.cpp > dialect)
        at.error("increase the CX C++ standard to match " + lib.name, "standard");
    if (lib.cpp_for_c || (lib.kind == "static" && lib.units.empty()))
        at.error("expected a static library with ordinary source files", "language");
    auto out = requirements(api.common, at);
    Strings sources;
    std::optional<Usage> all;
    for (const auto &u : lib.units) {
        Usage local = lib.common;
        local.append(u.options);
        if (all && *all != local)
            u.origin.error("per-source options need a native CX project", "option");
        all = std::move(local);
        sources.push_back(u.file);
    }
    if (all) {
        auto compile = requirements(*all, at);
        if (compile != out)
            out["compile"] = compile;
    }
    out["sources"] = sources;
    if (std::ranges::any_of(lib.units, [](const auto &u) { return u.c; })) {
        out["cStandard"] = lib.c;
        out["gnuC"] = lib.gnu_c;
    }
    thread_flags(out, lib.link, "linkThreads", at);
    thread_flags(out, api.link, "linkThreads", at);
    for (auto &[key, _] : lib.imports.items())
        if (!api.imports.contains(key))
            out["privateDependencies"].push_back(key);
    return out;
}

// An archive may retain a package-version directory alongside registry
// overlays. Never walk example/test trees looking for a plausible project.
string project_dir(const Path &root, const Json &record) {
    if (fs::is_regular_file(root / "CMakeLists.txt"))
        return {};
    auto version = record.at("version").get<string>();
    auto revision = version.find(".bcr.");
    if (revision != string::npos)
        version.erase(revision);
    if (version.starts_with("v"))
        version.erase(0, 1);
    string result;
    auto name = record.at("name").get<string>();
    for (const auto &entry : fs::directory_iterator(root)) {
        if (!entry.is_directory() || entry.is_symlink())
            continue;
        auto dir = u8(entry.path().filename());
        if (dir != name + "-" + version && dir != name + "-v" + version)
            continue;
        if (!fs::is_regular_file(entry.path() / "CMakeLists.txt"))
            continue;
        if (!result.empty())
            return {};
        result = dir;
    }
    return result;
}

void prefix_paths(Json &api, const string &dir) {
    if (dir.empty())
        return;
    for (auto key : {"sources", "includes"})
        if (api.contains(key))
            for (auto &item : api.at(key)) {
                auto rel = item.get<string>();
                item = rel == "." ? dir : dir + "/" + rel;
            }
    if (api.contains("compile"))
        prefix_paths(api.at("compile"), dir);
}

string select_target(const migration::cmake::Project &project, const string &name) {
    if (project.models.contains(name) || project.aliases.contains(name))
        return name;
    auto qualified = name + "::" + name;
    if (project.aliases.contains(qualified))
        return qualified;
    Strings matches;
    for (auto suffix : {"static", "_static", "-static"}) {
        auto it = project.models.find(name + suffix);
        if (it != project.models.end() && it->second.kind == "static")
            matches.push_back(it->first);
    }
    return matches.size() == 1 ? matches.front() : name;
}

// CMake runs only as the CX frontend. No executable, compiler invocation,
// script callback or raw command line crosses the dependency boundary.
Json translate(const Path &root, const Machine &target, const Json &binding, const Json &settings,
               Json &build, Json &generated) {
    auto &record = binding.at("upstream");
    auto &model = binding.at("model");
    string name = record.at("name"), requested = settings.value("target", name);
    Options options;
    options.arg = "cmake";
    options.migration_defines = {"BUILD_TESTING=OFF", "BUILD_SHARED_LIBS=OFF"};
    Json overrides = settings.value("options", Json::object());
    for (const auto &[k, v] : overrides.items()) {
        if (k.starts_with("CMAKE_") || k == "BUILD_SHARED_LIBS" || k == "BUILD_TESTING")
            fail("adapter", "reserved package context option " + k);
        options.migration_defines.push_back(k + (v.get<bool>() ? "=ON" : "=OFF"));
    }
    // Only registry edges already resolved from the recipe may satisfy
    // find_package. Host discovery and ad hoc downloads are never used.
    std::set<string> imports;
    for (auto &[alias, spec] : model.at("dependencies").items()) {
        auto dep = coordinate(spec.get<string>());
        auto mapped = dep.name + "::" + dep.name;
        if (!imports.insert(mapped).second)
            fail("adapter", "ambiguous CMake import " + mapped);
        options.migration_rules["imports"][alias] = {
            {"package", dep.name}, {"target", mapped}, {"dependency", spec}};
    }
    Json selected;
    for (string profile : {"Debug", "Release"}) {
        migration::Context ctx(root, options);
        ctx.consumer.select(target);
        migration::cmake::Project project(ctx, profile);
        Location at{ctx.entry};
        project.run(project.top, ctx.root / path(ctx.entry), at);
        if (project.top.value("CMAKE_BUILD_TYPE") != profile)
            at.error("package changed its parent configuration", "config");
        auto id = settings.contains("target") ? requested : select_target(project, name);
        auto [lib, api] = project.library(id);
        auto result = library_interface(lib, api, model.at("cpp"));
        Json outputs = Json::object();
        for (const auto &[rel, contents] : ctx.generated.items()) {
            // Keep compile inputs only. Intermediate templates, package
            // config, installer scripts and linker scripts stay virtual.
            static const std::set<Path> code = {".h",   ".hh",  ".hpp", ".hxx", ".inl", ".inc",
                                                ".ipp", ".tcc", ".c",   ".cpp", ".cc",  ".cxx"};
            if (!code.contains(path(rel).extension()))
                continue;
            auto &body = contents.get_ref<const string &>();
            auto folder = u8(ctx.root.parent_path()), native = folder;
            std::replace(native.begin(), native.end(), '/', '\\');
            if (body.contains(folder) || body.contains(native))
                at.error("generated source embeds an absolute path", "path");
            outputs[rel] = contents;
        }
        if (!selected.is_null() && generated != outputs)
            at.error("generated sources vary between Debug and Release", "matrix");
        generated = std::move(outputs);
        Json resolved = {{"target", lib.name},
                         {"kind", lib.kind},
                         {"origin", lib.origin.data()},
                         {"interface", result}};
        if (!selected.is_null() && selected != resolved)
            at.error("library usage varies between Debug and Release", "matrix");
        selected = std::move(resolved);
        build["inputs"][profile] = ctx.sources;
        build["options"][profile] = ctx.selections;
        for (auto &[key, value] : ctx.overrides)
            build["options"][profile][key] = value;
    }
    auto result = selected.at("interface");
    if (generated.empty())
        result = validate_interface(root, result, name);
    selected.erase("interface");
    build.update(selected);
    build["frontend"] = "cmake";
    return result;
}
} // namespace

Json package_interface(const Path &root, const Machine &target, Json &binding,
                       const Json &adapter) {
    auto &record = binding.at("upstream");
    auto alias = record.at("alias").get<string>();
    bool manual =
        adapter.contains("includes") || adapter.contains("defines") || adapter.contains("sources");
    manual = manual || adapter.contains("cStandard") || adapter.contains("gnuC");
    if (manual && adapter.contains("cmake"))
        fail("adapter",
             "select a CMake target or provide includes, sources and definitions directly");
    Json build = {{"format", "cx-upstream-build/1"},
                  {"system", target.id},
                  {"frontend", manual ? "adapter" : "headers"}};
    const auto &source = record.at("source");
    if (source.contains("payload")) {
        // A package containing a program is data. Never discover or run its build
        // scripts, probe host libraries, or add downloaded binaries to PATH.
        auto mode = source.at("payload").get<string>();
        if (mode != "auto" && mode != "headers" && mode != "binary")
            fail("adapter", "unknown package payload type");
        if (adapter.contains("cmake") || adapter.contains("sources") ||
            adapter.contains("cStandard") || adapter.contains("gnuC") ||
            (mode == "binary" && manual))
            fail("adapter", "cannot build a prepackaged binary or run its install scripts");
        Strings includes;
        if (mode != "binary") {
            if (adapter.contains("includes"))
                includes = adapter.at("includes").get<Strings>();
            else if (source.contains("includeDirs"))
                includes = source.at("includeDirs").get<Strings>();
            else
                for (string dir : {"include", "Library/include"})
                    if (fs::is_directory(root / path(dir)))
                        includes.push_back(dir);
        }
        if (includes.empty() && mode == "headers")
            fail("adapter", "no public headers in the package payload for " + alias);
        Json settings = {{"kind", includes.empty() ? "binary" : "headers"},
                         {"includes", includes},
                         {"sources", Json::array()},
                         {"defines", adapter.value("defines", Strings{})}};
        auto api = validate_interface(root, settings, alias);
        Strings files;
        for (const auto &entry : fs::recursive_directory_iterator(root)) {
            if (!entry.is_regular_file() || entry.is_symlink())
                continue;
            auto suffix = u8(entry.path().extension());
            std::ranges::transform(suffix, suffix.begin(), [](unsigned char c) {
                return char(c >= 'A' && c <= 'Z' ? c + 'a' - 'A' : c);
            });
            if (suffix != ".exe" && suffix != ".dll" && suffix != ".lib" && suffix != ".a" &&
                suffix != ".so" && suffix != ".dylib" && suffix != ".wasm")
                continue;
            auto rel = u8(entry.path().lexically_relative(root));
            std::replace(rel.begin(), rel.end(), '\\', '/');
            if (files.size() < 4096)
                files.push_back(std::move(rel));
            else {
                // Never publish a traversal-order dependent subset into the lock.
                build["inventoryOmitted"] = true;
                files.clear();
                break;
            }
        }
        if (!files.empty()) {
            std::ranges::sort(files);
            build["binaryFiles"] = std::move(files);
        }
        build["frontend"] = "payload";
        build["kind"] = api.at("kind");
        build["interface"] = api;
        record["build"] = std::move(build);
        return api;
    }
    Json result;
    auto dir = manual ? string{} : project_dir(root, record);
    auto project = dir.empty() ? root : local(root, dir, "build root");
    if (!manual && (adapter.contains("cmake") || fs::is_regular_file(project / "CMakeLists.txt"))) {
        Json generated;
        try {
            Json candidate = build;
            result = translate(project, target, binding, adapter.value("cmake", Json::object()),
                               candidate, generated);
            if (!dir.empty())
                candidate["directory"] = dir;
            build = std::move(candidate);
        } catch (const internal::Failure &e) {
            // Keep existing header discovery for packages outside the subset.
            // Never accept a partial target, an explicit request or unsafe input.
            if (adapter.contains("cmake") || e.code == "migration-path" ||
                e.code == "migration-limit" || e.code == "migration-changed" ||
                e.code == "migration-private" ||
                (!e.code.starts_with("migration-") && e.code != "adapter"))
                throw;
            Json reason = {{"code", e.code}};
            if (e.evidence.contains("diagnostics") && !e.evidence.at("diagnostics").empty()) {
                auto &where = e.evidence.at("diagnostics").front();
                for (auto key : {"file", "line", "column"})
                    reason[key] = where.at(key);
            }
            build["skippedCMake"] = reason;
        }
        if (!result.is_null()) {
            // Both profiles agreed. Write only to the isolated extraction
            // tree before hashing it. No fallback is allowed after this point.
            for (const auto &[rel, contents] : generated.items()) {
                auto file = local(project, rel, "package output");
                if (!rel.starts_with("cx-generated/") || fs::exists(file) || fs::is_symlink(file))
                    fail("migration-path", "unsafe generated package file " + rel);
                auto &body = contents.get_ref<const string &>();
                write(file, body);
                build["generated"][rel] = hash(body);
            }
            prefix_paths(result, dir);
            result = validate_interface(root, result, alias);
        }
    }
    if (result.is_null())
        result = validate_interface(root, adapter, alias);
    build["interface"] = result;
    record["build"] = std::move(build);
    return result;
}
} // namespace cx
