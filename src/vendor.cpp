#include "vendor.hpp"
#include "catalog_resolution.hpp"
#include <algorithm>
#include <regex>
namespace cx {
string dependency_alias(const Node &owner, const Node &dependency) {
    if (dependency.registry.is_null())
        return dependency.alias;
    auto upstream = dependency.registry.value("upstream", Json::object());
    for (auto table : {"dependencies", "privateDependencies"}) {
        if (!owner.cfg.contains(table))
            continue;
        for (auto &[key, request] : owner.cfg.at(table).items()) {
            if (upstream.contains("request") && request == upstream.at("request"))
                return key;
            if (key == dependency.cfg.at("name").get<string>() ||
                key == upstream.value("alias", ""))
                return key;
            if (request.is_string() && upstream_locator(request)) {
                auto addr = coordinate(request.get<string>());
                if (addr.registry == dependency.registry.at("index").get<string>() &&
                    addr.name == dependency.cfg.at("name").get<string>())
                    return key;
            }
        }
    }
    return dependency.cfg.at("name").get<string>();
}
Json vendor_record(const Plan &plan, const Node &node, SourceSnapshots &snapshots, size_t depth) {
    if (depth > 48 || node.is_host || !node.tools.empty() || !node.registry.contains("release"))
        fail("publish", "unsupported vendored dependency at " + node.id);
    auto &registry = node.registry;
    string digest = registry.at("release").at("source").at("sha256");
    if (source_digest(node.dir) != digest)
        fail("integrity", "dependency changed during publication: " + node.id);
    Json source = {{"project", "cx-vendor"}, {"path", "sha256/" + digest}, {"sha256", digest}};
    snapshots[node.dir] = source;
    Json origin = {{"registry", registry.at("index")}};
    auto spec = registry.value("upstream", Json::object());
    for (auto field : {"provider", "locator", "license"})
        if (spec.contains(field))
            origin[field] = spec.at(field);
    if (spec.contains("provenance") && spec.at("provenance").contains("commit"))
        origin["registryCommit"] = spec.at("provenance").at("commit");
    if (spec.contains("sourceProvenance"))
        origin["sourceCommit"] = spec.at("sourceProvenance").at("commit");
    if (spec.contains("catalog"))
        origin["catalog"] = spec.at("catalog");
    if (spec.contains("source") && spec.at("source").contains("recipeSha256")) {
        origin["recipeSha256"] = spec.at("source").at("recipeSha256");
        origin["archiveSha256"] = spec.at("source").at("sha256");
    }
    Json captured = {
        {"format", "cx-vendor/1"},         {"source", source},
        {"dependencies", Json::object()},  {"exports", node.cfg.value("exports", Strings{})},
        {"cpp", node.cfg.at("cpp")},       {"origin", origin},
        {"metadataTarget", plan.target.id}};
    if (imported_source(node))
        captured["interface"] = registry.at("interface");
    for (auto &child : node.deps) {
        auto &dep = plan.nodes.at(child);
        captured["dependencies"][dependency_alias(node, dep)] =
            vendor_record(plan, dep, snapshots, depth + 1);
    }
    return {
        {"name", node.cfg.at("name")}, {"version", node.cfg.at("version")}, {"vendor", captured}};
}
void validate_vendor(const Json &entry, size_t depth) {
    if (depth > 48)
        fail("index", "excessive nested dependencies");
    const auto &record = entry.at("vendor");
    const auto &source = record.at("source");
    auto name = entry.at("name").get<string>(), version = entry.at("version").get<string>();
    (void)coordinate("vendor:" + name + "@" + version);
    auto sha = source.at("sha256").get<string>();
    if (record.value("format", "") != "cx-vendor/1" || sha.size() != 64 ||
        sha.find_first_not_of("abcdef0123456789") != string::npos || source.size() != 3 ||
        source.at("project") != "cx-vendor" || source.at("path") != "sha256/" + sha ||
        !record.at("dependencies").is_object() || !record.at("exports").is_array())
        fail("index", "malformed source snapshot for " + name);
    (void)machine(record.at("metadataTarget"));
    if (record.contains("interface")) {
        auto &api = record.at("interface");
        for (auto k : {"includes", "sources", "defines"})
            if (!api.at(k).is_array())
                fail("index", "bad interface for " + name);
        if (!record.at("exports").empty())
            fail("index", "invalid vendor exports");
    } else if (record.at("exports").empty())
        fail("index", "no module exports for " + name);
    for (auto &[alias, child] : record.at("dependencies").items()) {
        (void)coordinate("vendor:" + alias);
        validate_vendor(child, depth + 1);
    }
}
Path native_git_source(Plan &plan, const Options &opt, const Json &release) {
    auto &src = release.at("source");
    string sha = src.at("sha256");
    if (sha.size() != 64 || sha.find_first_not_of("abcdef0123456789") != string::npos)
        fail("integrity", "invalid Git release digest");
    auto path = local(plan.root, ".cx/store/" + sha, "Git source");
    if (fs::exists(path))
        return native_source(plan.root, release, true);
    if (opt.command == "plan")
        fail("source", "run cx pkg fetch to restore Git release " + sha);
    Registry localIndex{"cx-index", "cx-index", {}};
    auto repo = git_package_source(localIndex, plan.root, opt, release);
    if (source_digest(repo.directory) != sha)
        fail("integrity", "Git release differs from registered source");
    Plan batch;
    batch.root = plan.root;
    if (opt.dry) {
        if (!plan.scratch)
            plan.scratch = std::make_shared<Temp>();
        batch.root = plan.scratch->dir;
    }
    auto &node = batch.nodes["cx-index:" + src.at("project").get<string>()];
    node.dir = repo.directory;
    node.registry = {{"release", release}};
    cache_sources(batch);
    return local(batch.root, ".cx/store/" + sha, "Git source");
}
string restore_vendor(UpstreamResolver &r, const Node &owner, const string &key, const Json &entry,
                      bool native) {
    validate_vendor(entry);
    const auto &info = entry.at("vendor");
    string name = entry.at("name"), version = entry.at("version"), alias = "vendor:" + name;
    string id = (native ? "host:" : "") + alias;
    Json release = {{"version", version},
                    {"source", info.at("source")},
                    {"exports", info.at("exports")},
                    {"dependencies", info.at("dependencies")},
                    {"cpp", info.at("cpp")},
                    {"metadataTarget", info.at("metadataTarget")}};
    auto &reg = owner.registry;
    auto registry = reg.at("index").get<string>();
    auto location = reg.value("upstream", Json::object()).value("provenance", Json::object());
    Json origin = {{"format", "cx-package/1"},
                   {"registry", registry},
                   {"provider", "vendored"},
                   {"alias", key},
                   {"name", name},
                   {"version", version},
                   {"locator", alias + "@" + version},
                   {"source", info.at("source")},
                   {"request", alias + "@" + version},
                   {"provenance", location},
                   {"origin", info.at("origin")},
                   {"dependencies", Json::array()}};
    Json binding = {{"index", registry},
                    {"release", release},
                    {"upstream", origin},
                    {"vendorId", hash(info.dump())}};
    if (r.mounted.contains(id)) {
        if (r.mounted.at(id).at("vendorId") != binding.at("vendorId"))
            fail("version", "mismatched embedded versions of " + name);
        return alias;
    }
    string sha = info.at("source").at("sha256");
    auto root = r.project.root;
    auto dir = local(root, ".cx/store/" + sha, "source cache");
    if (!fs::exists(dir)) {
        if (r.opt.command == "plan") {
            r.plan.issues.push_back("run cx pkg fetch to restore " + id);
            r.plan.missing_sources[id] = release;
            return {};
        }
        auto specs = registry_specs(r.project);
        if (specs.contains(registry)) {
            auto pin = location.value("commit", "");
            if (!r.registries.contains(registry))
                r.registries[registry] = open_registry(&r.project, r.opt, registry, pin);
            auto repo = r.registries.at(registry);
            if (repo.format == "catalog") {
                const auto &upstream = reg.at("upstream");
                auto selected = resolve_catalog_dependency(r.project, r.opt, repo,
                    Coordinate{registry, owner.cfg.at("name"), owner.cfg.at("version")},
                    upstream.value("adapter", Json::object()), reg);
                repo = std::move(selected.source);
                if (repo.format != "cx" && repo.format != "cx-index")
                    fail("catalog_material_required", "restoring a vendored payload needs its original published native index");
            }
            if (repo.provenance.value("commit", "") != pin)
                fail("integrity", "snapshot registry differs for " + name);
            dir = git_package_source(repo, root, r.opt, release).directory;
            if (r.opt.dry) {
                if (!r.plan.scratch)
                    r.plan.scratch = std::make_shared<Temp>();
                root = r.plan.scratch->dir;
            }
            Plan batch;
            batch.root = root;
            auto &node = batch.nodes[id];
            node.dir = dir;
            node.registry = binding;
            cache_sources(batch);
            dir = local(root, ".cx/store/" + sha, "vendored source");
        } else
            dir = native_source(root, release, r.opt.offline);
    }
    if (source_digest(dir) != sha)
        fail("integrity", "incorrect vendored source digest for " + name);
    if (info.contains("interface")) {
        auto api = validate_interface(dir / "src", info.at("interface"), name);
        if (api != info.at("interface"))
            fail("integrity", "invalid embedded interface for " + name);
        if (info.at("metadataTarget") != (native ? host().id : r.plan.target.id))
            fail("target", name + " has no reviewed source adapter for this target");
        Json deps = Json::object();
        for (auto &[dep, child] : info.at("dependencies").items()) {
            deps[dep] = "vendor:" + child.at("name").get<string>() + "@" +
                        child.at("version").get<string>();
            binding["upstream"]["dependencies"].push_back({{"name", child.at("name")},
                                                           {"version", child.at("version")},
                                                           {"alias", dep},
                                                           {"role", "target"}});
        }
        binding["interface"] = api;
        binding["model"] = {{"name", name},
                            {"version", version},
                            {"cpp", owner.cfg.at("cpp")},
                            {"platform", owner.cfg.at("platform")},
                            {"toolchain", owner.cfg.at("toolchain")},
                            {"requires", owner.cfg.at("requires")},
                            {"dependencies", deps},
                            {"buildDependencies", Json::object()},
                            {"generate", Json::object()}};
    }
    r.project.dirs[id] = dir;
    r.mounted[id] = binding;
    return alias;
}
} // namespace cx
