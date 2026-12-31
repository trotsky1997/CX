#include "upstream.hpp"
#include "homebrew.hpp"
#include "conda.hpp"
#include "conan.hpp"
#include "registry_build.hpp"
#include "vendor.hpp"
#include "catalog_resolution.hpp"
#include "cps_consumer.hpp"
#include <cctype>
#include <algorithm>
#include <functional>
#include <regex>

namespace cx {
namespace {
class PlatformTest {
    const string &text;
    const Machine &target;
    const Options &opt;
    size_t pos = 0;
    void space() {
        pos = text.find_first_not_of(" \t\r\n", pos);
        if (pos == string::npos)
            pos = text.size();
    }
    bool take(const string &token) {
        space();
        if (text.compare(pos, token.size(), token) != 0)
            return false;
        size_t after = pos + token.size();
        if (token.size() > 1 && after < text.size() &&
            std::isalnum(static_cast<unsigned char>(text[after])))
            return false;
        pos = after;
        return true;
    }
    bool atom(unsigned depth) {
        if (depth > 48)
            fail("platform", "platform predicate is too deeply nested");
        if (take("!") || take("not"))
            return !atom(depth + 1);
        if (take("(")) {
            auto answer = expression(depth + 1);
            if (!take(")"))
                fail("platform", "missing ')' in " + text);
            return answer;
        }
        space();
        size_t start = pos;
        while (pos < text.size() && std::isalnum(static_cast<unsigned char>(text[pos])))
            pos++;
        auto id = text.substr(start, pos - start);
        if (id == "linux" || id == "windows")
            return target.os == id;
        if (id == "mingw")
            return target.os == "windows" && target.abi == "gnu";
        if (id == "osx" || id == "apple")
            return target.os == "macos";
        if (id == "arm" || id == "arm64")
            return target.arch == "aarch64";
        if (id == "x64")
            return target.arch == "x86_64";
        if (id == "wasm32")
            return target.arch == "wasm32";
        if (id == "static")
            return true;
        if (id == "staticcrt")
            return opt.static_runtime;
        static const std::set<string> other = {
            "x86",     "arm32",  "arm64ec", "mips64",     "uwp",      "xbox",   "android",
            "ohos",    "ios",    "tvos",    "watchos",    "visionos", "bsd",    "freebsd",
            "openbsd", "netbsd", "solaris", "emscripten", "qnx",      "vxworks"};
        if (other.contains(id))
            return false;
        fail("platform", "unrecognized vcpkg predicate in " + text);
    }
    bool conjunction(unsigned depth) {
        bool value = atom(depth);
        while (take("&") || take("and")) {
            bool other = atom(depth);
            value = value && other;
        }
        return value;
    }
    bool expression(unsigned depth) {
        bool value = conjunction(depth);
        while (take("|") || take(",")) {
            bool other = conjunction(depth);
            value = value || other;
        }
        return value;
    }

  public:
    PlatformTest(const string &s, const Machine &m, const Options &o)
        : text(s), target(m), opt(o) {}
    bool evaluate() {
        if (text.empty())
            return true;
        if (text.size() > 1024)
            fail("platform", "oversized vcpkg predicate");
        bool value = expression(0);
        space();
        if (pos != text.size())
            fail("platform", "unexpected token in " + text);
        return value;
    }
};
void select_port(Json &record, const Json &adapter, const Machine &target, const Options &opt,
                 Json &childAdapters) {
    auto accepts = [&](const string &condition) {
        return PlatformTest(condition, target, opt).evaluate();
    };
    if (!accepts(record.value("supports", "")))
        fail("platform", record.at("locator").get<string>() + " does not support " + target.id);
    auto &edges = record.at("dependencies");
    auto features = record.value("features", Json::object());
    auto defaults = record.value("default-features", Json::array());
    auto selected = adapter.value("features", defaults);
    if (adapter.value("defaultFeatures", false))
        for (auto &def : defaults)
            selected.push_back(def);
    std::set<string> wanted;
    for (auto &item : selected) {
        if (item.is_object() && !accepts(item.value("platform", "")))
            continue;
        auto key = item.is_string() ? item.get<string>() : item.at("name").get<string>();
        if (!features.contains(key))
            fail("feature", "unknown vcpkg feature " + key);
        if (!wanted.insert(key).second)
            continue;
        auto &f = features.at(key);
        if (!accepts(f.value("supports", "")))
            fail("platform", "unsupported vcpkg feature " + key + " for " + target.id);
        for (auto &entry : f.value("dependencies", Json::array())) {
            auto edge = entry.is_string() ? Json{{"name", entry}} : entry;
            edge["role"] = edge.value("host", false) ? "host" : "target";
            edge["feature"] = key;
            if (edge.contains("platform"))
                edge["condition"] = edge.at("platform");
            edges.push_back(edge);
        }
    }
    record["selectedFeatures"] = wanted;
    for (auto &dep : edges) {
        dep["active"] = accepts(dep.value("condition", ""));
        if (!dep.at("active").get<bool>() || dep.at("role") != "target")
            continue;
        if (dep.contains("features") || !dep.value("default-features", true)) {
            auto name = dep.at("name").get<string>();
            auto &nested = childAdapters[name];
            if (!nested.is_object())
                nested = Json::object();
            nested["defaultFeatures"] = dep.value("default-features", true);
            if (!nested.contains("features"))
                nested["features"] = Json::array();
            for (auto &request : dep.value("features", Json::array())) {
                if (request.is_object() && !accepts(request.value("platform", "")))
                    continue;
                nested["features"].push_back(request.is_string() ? request : request.at("name"));
            }
        }
        if (dep.contains("version>="))
            childAdapters[dep.at("name").get<string>()]["minimum"] = dep.at("version>=");
    }
}
Path cached_source(const Path &root, const Json &binding) {
    auto sha = binding.at("release").at("source").at("sha256").get<string>();
    static const std::regex digest("^[0-9a-f]{64}$");
    if (!std::regex_match(sha, digest))
        fail("integrity", "malformed registry source checksum");
    auto p = local(root, ".cx/store/" + sha, "upstream source");
    if (!fs::exists(p))
        return {};
    if (fs::is_symlink(root / ".cx/store" / sha) || !fs::is_directory(p) || source_digest(p) != sha)
        fail("integrity", "damaged package cache " + u8(p));
    return p;
}
Path publish_source(const Path &root, const Path &dir, const Json &binding, const string &id) {
    string expected = binding.at("release").at("source").at("sha256");
    if (source_digest(dir) != expected)
        fail("integrity", "upstream tree digest mismatch for " + id);
    Plan batch;
    batch.root = root;
    auto &node = batch.nodes[id];
    node.dir = dir;
    node.registry = binding;
    cache_sources(batch);
    return cached_source(root, binding);
}
Json select_native(const Registry &reg, const Coordinate &c) {
    if (reg.format == "cx")
        return git_release(reg.directory, c.name, c.version);
    const auto index = native_index(reg.directory);
    auto &packages = index.at("packages");
    if (!packages.contains(c.name))
        fail("missing", "registry has no package " + c.name);
    auto &versions = packages.at(c.name).at("versions");
    for (auto r = versions.rbegin(); r != versions.rend(); ++r) {
        if (!c.version.empty() && r->at("version") != c.version)
            continue;
        if (r->value("yanked", false))
            continue;
        return *r;
    }
    fail("version", "no active release for " + c.str());
}
} // namespace
string UpstreamResolver::mount(const string &key, const Json &request, bool native,
                               const Json &cfg) {
    const bool direct = request.is_object();
    auto c = direct ? Coordinate{"git", request.value("package", key), request.value("version", "")}
                    : coordinate(request.get<string>());
    auto alias = c.package();
    auto id = (native ? "host:" : "") + alias;
    auto specs = registry_specs(project);
    Json spec = direct ? request : specs.value(c.registry, Json::object());
    auto adapter =
        cfg.value("adapters", Json::object())
            .value(key, project.meta.value("adapters", Json::object()).value(key, Json::object()));
    Json requirement = {{"spec", spec}, {"version", c.version}, {"adapter", adapter}};
    if (mounted.contains(id)) {
        if (requirements.at(id) != requirement) {
            auto old = requirements.at(id);
            const auto &chosen = mounted.at(id).at("upstream");
            if (chosen.at("provider") == "conda-forge" && old.at("spec") == spec) {
                auto left = old.at("adapter"), right = adapter;
                left.erase("condaMatch");
                right.erase("condaMatch");
                auto v = chosen.at("version").get<string>();
                auto &build = chosen.at("conda-forge");
                if (left == right && (c.version.empty() || c.version == v ||
                                      c.version == v + "#" + build.at("buildNumber").dump()) &&
                    conda_matches(v, build.at("build"), adapter.value("condaMatch", "")))
                    return alias;
            }
            if (!direct && old.at("adapter") == adapter && old.at("spec") == spec &&
                (c.version.empty() || mounted.at(id).at("release").at("version") == c.version))
                return alias;
            fail("version", "conflicting Git source, version or adapter for " + id);
        }
        return alias;
    }
    requirements[id] = requirement;
    bool updating =
        opt.command == "update" && (opt.arg.empty() || opt.arg == key || opt.arg == id ||
                                    opt.arg == c.name || opt.arg == alias);
    Json locked = nullptr;
    if (frozen.contains(id) && !updating) {
        auto &entry = frozen.at(id).at("registry");
        if (entry.contains("upstream") && entry.at("upstream").at("request") == request &&
            entry.at("upstream").at("spec") == spec &&
            entry.at("upstream").at("adapter") == adapter)
            locked = entry;
    }
    if (opt.locked && locked.is_null())
        fail("locked", "no matching registry lock entry for " + id);
    auto finish = [&](const Path &source, const Json &binding) {
        if (binding.contains("model")) {
            const auto &api = binding.at("interface");
            if (validate_interface(source / "src", api, c.name) != api)
                fail("integrity", "invalid locked source interface for " + id);
        }
        if (project.dirs.contains(id) && project.dirs.at(id) != source)
            fail("identity", "multiple source trees for " + id);
        project.dirs[id] = source;
        mounted[id] = binding;
        return alias;
    };
    if (!locked.is_null()) {
        auto hit = cached_source(project.root, locked);
        if (!hit.empty())
            return finish(hit, locked);
    }
    if (opt.command == "plan") {
        if (!plan.missing_sources.contains(id)) {
            auto release = locked.is_null()
                               ? Json{{"version", c.version.empty() ? "unresolved" : c.version},
                                      {"source", {{"project", c.name}, {"sha256", nullptr}}}}
                               : locked.at("release");
            release["transport"] = spec.contains("git") ? "git" : c.registry;
            if (!direct && spec.value("format", string{}) == "catalog") {
                auto catalog = local_catalog_registry(&project, opt, c.registry, spec);
                auto observation = select_catalog_record(catalog, c.name, c.version, adapter);
                release["catalog"] = catalog_record_context(catalog, observation);
            }
            plan.missing_sources[id] = release;
            plan.issues.push_back("run cx fetch to resolve or restore " + id);
        }
        return {};
    }
    Path root = project.root;
    if (opt.dry) {
        if (!plan.scratch)
            plan.scratch = std::make_shared<Temp>();
        root = plan.scratch->dir;
    }
    string pin =
        locked.is_null() ? string() : locked.at("upstream").at("provenance").value("commit", "");
    auto cache_key = direct ? "git:" + hash(spec.dump()) : c.registry;
    if (!registries.contains(cache_key))
        registries[cache_key] = direct ? git_snapshot(project.root, opt, "git", spec, pin)
                                       : open_registry(&project, opt, c.registry, pin);
    auto reg = registries.at(cache_key);
    Json catalog_selection = nullptr;
    string dependency_registry = c.registry;
    if (reg.format == "catalog") {
        auto selected = resolve_catalog_dependency(project, opt, reg, c, adapter, locked);
        catalog_selection = std::move(selected.observation);
        dependency_registry = selected.coordinate.registry;
        reg = std::move(selected.source);
    }
    auto material_adapter = adapter;
    material_adapter.erase("catalog");
    if (!pin.empty() && reg.provenance.value("commit", "") != pin)
        fail("locked", "inconsistent commits for " + c.registry);
    Json record = {
        {"format", "cx-package/1"}, {"registry", c.registry}, {"provider", reg.format},
        {"name", c.name},           {"alias", key},           {"spec", spec},
        {"request", request},       {"adapter", adapter},     {"provenance", reg.provenance}};
    if (!catalog_selection.is_null()) record["catalog"] = catalog_selection;
    Json binding = {{"index", c.registry}};
    if (reg.format != "conda-forge" && adapter.contains("condaBuild"))
        fail("adapter", "conda-build needs a conda-forge registry");
    if (reg.format != "conan" && (adapter.contains("options") || conan_range(c.version)))
        fail("adapter", "Conan options and bracket ranges require a Conan registry");
    if (reg.format == "cx" || reg.format == "cx-index") {
        auto release = select_native(reg, c);
        match_catalog_material(catalog_selection, release);
        if (release.contains("name"))
            release.erase("name");
        if (!locked.is_null() && release != locked.at("release"))
            fail("integrity", "Git metadata differs from the lock for " + alias);
        auto files =
            reg.format == "cx-index" && reg.directory.empty() &&
                    !release.at("source").contains("git")
                ? Registry{reg.name, "cx", native_source(project.root, release, opt.offline),
                           reg.provenance}
                : git_package_source(reg, project.root, opt, release);
        record["version"] = release.at("version");
        record["locator"] = alias + "@" + release.at("version").get<string>();
        record["source"] = release.at("source");
        record["dependencies"] = Json::array();
        for (auto &[k, dep] : release.at("dependencies").items()) {
            Json edge = {{"name", k}, {"alias", k}, {"role", "target"}};
            if (dep.is_object() && dep.contains("name"))
                edge.update(dep);
            else
                edge["request"] = dep;
            record["dependencies"].push_back(edge);
        }
        if (files.provenance != reg.provenance)
            record["sourceProvenance"] = files.provenance;
        binding["upstream"] = record;
        binding["release"] = release;
        if (!locked.is_null() && binding != locked)
            fail("integrity", "Git identity differs from lock for " + id);
        return finish(publish_source(root, files.directory, binding, id), binding);
    }
    if (locked.is_null()) {
        auto row = upstream_package(reg, c.name, c.version, true, native ? host() : plan.target, material_adapter);
        auto metadata = row.at("package");
        match_catalog_material(catalog_selection, metadata);
        if (adapter.contains("minimum")) {
            bool good = false, selected = false;
            auto min = adapter.at("minimum").get<string>();
            for (auto &release : metadata.at("releases")) {
                auto v = release.at("version").get<string>();
                if (v == metadata.at("version").get<string>())
                    selected = true;
                if (v == min || v.substr(0, v.find('#')) == min) {
                    good = selected;
                    break;
                }
            }
            if (!good)
                fail("version", "unsatisfied minimum version for " + c.name + ": " +
                                    adapter.at("minimum").get<string>());
        }
        metadata.erase("releases");
        record.update(metadata);
        if (!catalog_selection.is_null()) record["catalog"] = catalog_selection;
        select_bottle(record, material_adapter);
        auto v = record.at("version").get<string>();
        Json childAdapters = Json::object();
        if (reg.format == "vcpkg")
            select_port(record, material_adapter, native ? host() : plan.target, opt, childAdapters);
        else if (adapter.contains("features"))
            fail("feature", "[adapters.*].features is defined for vcpkg ports");
        if (reg.format == "conan")
            conan_options(record, material_adapter.value("options", Json::object()));
        auto apiDeps = adapter.value("dependencies", Json::object());
        if (!adapter.contains("dependencies")) {
            if (reg.format == "conan" && record.at("source").contains("unresolvedRequirements"))
                fail("adapter", "computed Conan requirements need [adapters." + key +
                                    "].dependencies in cx.toml");
            for (auto &edge : record.at("dependencies")) {
                if (edge.value("role", "target") != "target" || !edge.value("active", true))
                    continue;
                auto name = edge.at("name").get<string>();
                auto constraint = edge.value("version", "");
                if (reg.format == "conda-forge" && !edge.value("constraint", "").empty()) {
                    auto &child = childAdapters[name];
                    if (child.contains("condaMatch") && child.at("condaMatch") != edge.at("constraint"))
                        fail("adapter", "conflicting Conda requirements for " + name);
                    child["condaMatch"] = edge.at("constraint");
                }
                if ((reg.format != "vcpkg" && (edge.contains("condition") ||
                                               !edge.value("features", Json::array()).empty())) ||
                    (!constraint.empty() && constraint.find_first_of("><=^~ |*") != string::npos &&
                     (reg.format != "conan" || !conan_range(constraint))))
                    fail("adapter", "declare [adapters." + key +
                                        "].dependencies to select conditional dependency " + name);
                string spec = dependency_registry + ":" + name;
                if (!constraint.empty())
                    spec += "@" + constraint;
                if (name.contains('@') && constraint.empty())
                    spec += "@stable";
                auto parsed = coordinate(spec);
                apiDeps[name] = parsed.str();
            }
        }
        Json pins = Json::object();
        for (auto &[key, raw] : apiDeps.items()) {
            auto dep = coordinate(raw.get<string>());
            pins[key] = {{"name", dep.name}, {"version", dep.version}, {"registry", dep.registry}};
        }
        binding["upstream"] = record;
        binding["release"] = {{"version", v}, {"exports", Json::array()}, {"dependencies", pins}};
        binding["model"] = {{"name", c.name},
                            {"version", v},
                            {"cpp", cfg.at("cpp")},
                            {"platform", cfg.at("platform")},
                            {"toolchain", cfg.at("toolchain")},
                            {"requires", cfg.at("requires")},
                            {"dependencies", apiDeps},
                            {"buildDependencies", Json::object()},
                            {"generate", Json::object()},
                            {"adapters", childAdapters}};
    } else
        binding = locked;
    auto settings = opt;
    settings.target = native ? host().id : plan.target.id;
    if (!opt.archive.empty() && request != opt.arg &&
        (direct || !opt.arg.contains(':') || c.str() != coordinate(opt.arg).str()))
        settings.archive.clear();
    auto directory = install_upstream(root, reg, settings, binding, material_adapter);
    if (!locked.is_null() && locked != binding)
        fail("integrity", "resolved release differs from lock for " + id);
    return finish(directory, binding);
}
bool imported_source(const Node &n) { return n.registry.contains("model"); }
void upstream_flags(Strings &flags, const Plan &plan, const Node &node, bool tests, const string& backend) {
    cps_compile_arguments(flags, plan, node, backend, tests);
    std::set<string> visited;
    std::function<void(const Node &)> includes = [&](const Node &n) {
        if (!visited.insert(n.id).second)
            return;
        if (imported_source(n)) {
            const auto &api = n.registry.at("interface");
            const auto &use = n.id == node.id && api.contains("compile") ? api.at("compile") : api;
            if (use.value("threads", false))
                flags.emplace_back("-pthread");
            for (auto &inc : use.at("includes")) {
                auto dir = inc == "." ? n.dir / "src"
                                      : local(n.dir / "src", inc.get<string>(), "include path");
                if (!fs::is_directory(dir))
                    fail("integrity", "missing include tree for " + n.id);
                flags.insert(flags.end(), {"-isystem", u8(dir)});
            }
            for (auto &def : use.at("defines"))
                flags.push_back("-D" + def.get<string>());
        }
        for (auto &dep : n.deps)
            if (n.id == node.id || std::ranges::find(n.private_deps, dep) == n.private_deps.end())
                includes(plan.nodes.at(dep));
    };
    includes(node);
    if (tests)
        for (auto &dep : node.dev_deps)
            includes(plan.nodes.at(dep));
}
bool upstream_threads(const Plan &plan, const Node &node, bool tests) {
    std::set<string> visited;
    auto needs = [&](auto &&self, const Node &n) -> bool {
        if (!visited.insert(n.id).second)
            return false;
        if (imported_source(n) && n.registry.at("interface").value("linkThreads", false))
            return true;
        for (const auto &dep : n.deps)
            if (self(self, plan.nodes.at(dep)))
                return true;
        return false;
    };
    if (needs(needs, node))
        return true;
    if (tests)
        for (const auto &dep : node.dev_deps)
            if (needs(needs, plan.nodes.at(dep)))
                return true;
    return false;
}
} // namespace cx
