// SPDX-License-Identifier: Apache-2.0
#include "cps_consumer.hpp"
#include "cps_version_expression.hpp"
#include "cps_material.hpp"
#include "cps_lock.hpp"
#include <algorithm>
#include <functional>
#include <set>

namespace cx {
namespace {
[[noreturn]] void cps_failure(const string& code, const string& message, const Path& source = {}) {
    internal::Failure error("cps", message);
    error.evidence = {{"provider", "cps"}, {"code", code}, {"source", u8(source)}};
    throw error;
}
template<class T> T consume(cps::Result<T> value) {
    if (!value) cps_failure(value.error().code, value.error().message, value.error().source);
    return std::move(*value);
}
Json platform(const Machine& target) {
    Json result = {{"isa", target.arch}, {"kernel", target.os == "macos" ? "darwin" : target.os}};
    if (target.os == "windows") {
        result["c_runtime"] = target.abi == "msvc" ? "msvcrt" : "mingw";
        result["cpp_runtime"] = target.abi == "msvc" ? "msvc" : "libstdc++";
    }
    return result;
}
cps::Usage usage(const Json& data) {
    cps::Usage result;
    result.includes = data.value("includes", Strings{});
    result.embeds = data.value("embeds", Strings{});
    result.definitions = data.value("definitions", Strings{});
    result.compile_flags = data.value("compile_flags", Strings{});
    result.compile_features = data.value("compile_features", Strings{});
    result.link_libraries = data.value("link_libraries", Strings{});
    result.link_flags = data.value("link_flags", Strings{});
    result.link_features = data.value("link_features", Strings{});
    result.link_languages = data.value("link_languages", Strings{});
    result.runtime_files = data.value("runtime_files", Strings{});
    result.tools = data.value("tools", Strings{});
    result.module_metadata = data.value("module_metadata", Strings{});
    return result;
}
void append(Strings& target, const Json& values) {
    for (const auto& value : values) target.push_back(value.get<string>());
}
string backend_name(const string& backend) {
    if (backend == "gcc" || backend.empty()) return "gnu";
    return backend;
}
void materials(const cps::Usage& use) {
    for (const auto& name : use.includes)
        if (!fs::is_directory(path(name))) cps_failure("missing-include", "CPS include directory is absent", path(name));
    for (const auto& name : use.link_libraries) {
        const auto file = path(name);
        if ((file.is_absolute() || name.contains('/') || name.contains('\\')) && !fs::is_regular_file(file))
            cps_failure("missing-library", "CPS link material is absent", file);
    }
    for (const auto& name : use.runtime_files)
        if (!fs::is_regular_file(path(name))) cps_failure("missing-runtime", "CPS runtime material is absent", path(name));
    // Tool paths remain metadata; consuming an installed library never runs them.
}
void standard_features(cps::Usage& use, int standard) {
    Strings remaining;
    for (const auto& feature : use.compile_features) {
        const auto start = feature.starts_with("cxx_std_") ? 8u : feature.starts_with("cxx") ? 3u : 0u;
        if (start && feature.size() == start + 2 && feature[start] >= '0' && feature[start] <= '9' &&
            feature[start+1] >= '0' && feature[start+1] <= '9') {
            const auto required = (feature[start]-'0')*10 + feature[start+1]-'0';
            if (standard < required) cps_failure("language-mode", "CPS component requires C++" + std::to_string(required));
        } else remaining.push_back(feature);
    }
    use.compile_features = std::move(remaining);
}
template<class Visit> void selected_nodes(const Plan& plan, const Node& node, bool tests, bool public_only, Visit visit) {
    std::set<string> seen;
    std::function<void(const Node&)> walk = [&](const Node& current) {
        if (!seen.insert(current.id).second) return;
        if (installed_cps(current)) visit(current);
        for (const auto& id : current.deps)
            if (!public_only || current.id == node.id || std::ranges::find(current.private_deps, id) == current.private_deps.end())
                walk(plan.nodes.at(id));
    };
    walk(node);
    if (tests) for (const auto& id : node.dev_deps) walk(plan.nodes.at(id));
}
}

bool installed_cps(const Node& node) { return node.cfg.contains("installedCps"); }

Node cps_dependency_node(const string& id, const Json& request, const Path& declaring_directory,
                         const Machine& target, const Json& consumer, const Options& options, const Json& retained) {
    auto dependency = consume(cps::project::parse_dependency(request, declaring_directory));
    dependency.search.windows = target.os == "windows";
    const auto target_platform = platform(target);
    std::vector<cps::Package> packages;
    std::map<string, std::size_t> loaded;
    auto accept = [&](const string& name, const string& version, bool exact, std::optional<Path> explicit_file,
                      cps::SearchOptions search) {
        if (loaded.contains(name)) {
            const auto& candidate = packages[loaded.at(name)];
            if (!version.empty() && !consume(cps::version_requirement_matches(candidate, version, exact)))
                cps_failure("version-conflict", "incompatible CPS requirement for " + name, candidate.descriptor);
            return;
        }
        if (packages.size() >= 256) cps_failure("package-limit", "CPS package closure exceeds 256 packages");
        std::vector<Path> files;
        if (explicit_file) files.push_back(*explicit_file);
        else files = consume(cps::find_candidates(name, search));
        std::optional<cps::Package> selected;
        for (const auto& file : files) {
            auto candidate = consume(cps::load_package(file));
            if (candidate.name != name) {
                if (explicit_file) cps_failure("package-name", "CPS descriptor declares " + candidate.name + " rather than " + name, file);
                continue;
            }
            if (!version.empty() && !consume(cps::version_requirement_matches(candidate, version, exact))) continue;
            if (!consume(cps::platform_matches(candidate.platform, target_platform))) continue;
            if (candidate.raw.contains("abi"))
                cps_failure("unsupported-abi-extension", "custom CPS ABI extensions require an explicit native ABI adapter", file);
            if (candidate.raw.contains("generated_free") && candidate.raw.at("generated_free") != true)
                cps_failure("requires-generation", "the CPS descriptor does not declare directly installed consumption", file);
            selected = std::move(candidate);
            break; // Preserve the explicit search order; do not rank separate prefixes by version.
        }
        if (!selected) cps_failure("missing-package", "no explicit local CPS package satisfies " + name,
                                  explicit_file.value_or(declaring_directory));
        loaded[name] = packages.size();
        packages.push_back(std::move(*selected));
    };
    accept(dependency.package, dependency.version, dependency.exact, dependency.descriptor, dependency.search);
    for (std::size_t index = 0; index < packages.size(); ++index) {
        const auto requirements = packages[index].requirements;
        auto search = dependency.search;
        search.prefixes.insert(search.prefixes.begin(), packages[index].prefix);
        for (const auto& [name, requirement] : requirements.items()) {
            string version;
            if (requirement.is_string()) version = requirement.get<string>();
            else if (requirement.is_object()) version = requirement.value("version", string{});
            else cps_failure("requirement", "unsupported CPS package requirement for " + name, packages[index].descriptor);
            accept(name, version, false, std::nullopt, search);
        }
    }
    cps::ResolveOptions resolution_options;
    resolution_options.target = target_platform;
    resolution_options.preferences = dependency.preferred_configuration.empty()
        ? Strings{options.release ? "Release" : "Debug"} : Strings{dependency.preferred_configuration};
    Strings requested;
    if (dependency.components.empty()) requested.push_back(dependency.package);
    else for (const auto& component : dependency.components)
        requested.push_back(component.starts_with(dependency.package + ":") ? component : dependency.package + ":" + component);
    if (!dependency.preferred_configuration.empty())
        for (auto& component : requested) component += "@" + dependency.preferred_configuration;
    auto resolution = consume(cps::resolve(packages, requested, resolution_options));
    materials(resolution.usage);
    const auto material = consume(cps::material_record(resolution, packages, "gnu"));
    auto locks = cps::make_lock_records(packages, resolution);
    if (!locks) cps_failure("lock-record", locks.error().message);
    Json records = Json::array();
    for (const auto& record : *locks) records.push_back(cps::lock_record_json(record));
    Json identity = {{"request", request}, {"descriptor", u8(packages.front().descriptor)},
        {"prefix", u8(packages.front().prefix)}, {"selected", resolution.selected},
        {"usage", cps::usage_json(resolution.usage)}, {"material", material}, {"locks", records},
        {"target", target_platform}, {"installed", true}};
    if (options.locked) {
        if (!retained.is_object() || retained.value("config", Json::object()).value("installedCps", Json{}) != identity)
            cps_failure("locked", "the explicit CPS selection differs from the retained package lock", packages.front().descriptor);
        for (const auto& row : records) {
            auto record = cps::lock_record_from_json(row);
            if (!record) cps_failure("lock-record", record.error().message);
            auto restored = cps::restore_lock_record(*record, packages);
            if (!restored) cps_failure("locked", restored.error().message);
        }
    }
    Json cfg = {{"name", packages.front().name}, {"version", packages.front().version}, {"cpp", consumer.value("cpp", 23)},
        {"requires", consumer.value("requires", Json::object())}, {"dependencies", Json::object()},
        {"buildDependencies", Json::object()}, {"generate", Json::object()}, {"installedCps", std::move(identity)}};
    return Node{id, id, packages.front().prefix, id.starts_with("host:"), std::move(cfg), {}, {}};
}

Json cps_backend_arguments(const Plan& plan, const Node& node, const string& backend, bool tests, bool installed_module_adapter) {
    Json result = {{"compile", Json::array()}, {"link", Json::array()}, {"runtimeFiles", Json::array()}, {"materials", Json::array()}};
    const auto selected_backend = backend_name(backend);
    const auto collect = [&](const Node& dependency, bool compile) {
        auto use = usage(dependency.cfg.at("installedCps").at("usage"));
        if (!use.module_metadata.empty() && !(selected_backend == "msvc" && installed_module_adapter))
            cps_failure("unsupported-module-metadata", "CPS module material requires the connected MSVC installed-IFC adapter; this backend does not consume it", dependency.dir);
        standard_features(use, node.cfg.value("cpp", 23));
        if (selected_backend != "msvc") {
            for (const auto& flag : use.compile_flags) validate_native_option(flag, false);
            for (const auto& flag : use.link_flags) validate_native_option(flag, true);
        } else if (!use.compile_flags.empty() || !use.link_flags.empty()) {
            cps_failure("msvc-flags", "raw CPS flags require an explicit supported MSVC flag translation", dependency.dir);
        }
        auto arguments = consume(cps::native_arguments(use, selected_backend));
        for (const char* field : {"compile", "link", "runtimeFiles"}) {
            if (compile != (string(field) == "compile")) continue;
            for (const auto& item : arguments.at(field)) result[field].push_back(item);
        }
        if (!compile) {
            auto material = dependency.cfg.at("installedCps").at("material");
            material["backend"] = selected_backend;
            material["native_arguments"] = arguments;
            result["materials"].push_back(std::move(material));
        }
    };
    selected_nodes(plan, node, tests, false, [&](const Node& dependency) { collect(dependency, false); });
    selected_nodes(plan, node, tests, true, [&](const Node& dependency) { collect(dependency, true); });
    return result;
}
void cps_compile_arguments(Strings& args, const Plan& plan, const Node& node, const string& backend, bool tests) {
    append(args, cps_backend_arguments(plan, node, backend, tests).at("compile"));
}
bool cps_link_arguments(Strings& args, const Plan& plan, const Node& node, const string& backend, bool tests) {
    const auto data = cps_backend_arguments(plan, node, backend, tests);
    append(args, data.at("link"));
    if (plan.target.os != "windows") {
        std::set<Path> directories;
        for (const auto& file : data.at("runtimeFiles")) directories.insert(path(file.get<string>()).parent_path());
        for (const auto& directory : directories)
            args.insert(args.end(), {"-Xlinker", "-rpath", "-Xlinker", u8(directory)});
    }
    return !data.at("materials").empty();
}
void stage_cps_runtime(const Plan& plan, const Node& node, const Path& executable, bool tests) {
    if (plan.target.os != "windows") return;
    const auto data = cps_backend_arguments(plan, node, "gnu", tests);
    if (data.at("runtimeFiles").empty()) return;
    const auto directory = executable.parent_path();
    const auto receipt = directory / (u8(executable.filename()) + ".cps-runtime.json");
    if (fs::is_symlink(receipt)) cps_failure("runtime-path", "CPS runtime receipt is a symbolic link", receipt);
    Json previous = fs::is_regular_file(receipt) ? Json::parse(read(receipt)) : Json::object();
    Json copied = Json::object();
    for (const auto& value : data.at("runtimeFiles")) {
        const auto source = path(value.get<string>());
        const auto name = u8(source.filename());
        const auto destination = directory / source.filename();
        if (source == destination) continue;
        if (fs::is_symlink(destination) || (fs::exists(destination) && previous.value(name, string{}) != u8(source)))
            cps_failure("runtime-conflict", "CPS runtime would overwrite an unrelated output", destination);
        if (copied.contains(name) && copied.at(name) != u8(source))
            cps_failure("runtime-conflict", "different CPS runtime files have the same output name", destination);
        fs::copy_file(source, destination, fs::copy_options::overwrite_existing);
        copied[name] = u8(source);
    }
    write(receipt, copied.dump(2) + "\n");
}
}

