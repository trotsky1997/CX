#include "vendor.hpp"
#include <iostream>
#include "cppfront.hpp"
#include "upstream.hpp"
#include "sdk.hpp"
#include "service.hpp"
#include "output.hpp"
#include "cps_consumer.hpp"
#include "project_lock_context.hpp"
#include "dependency_resolution_work.hpp"
#include <algorithm>
#include <array>
#include <charconv>
#include <functional>
#include <sstream>

namespace cx {
bool satisfies(const string &actual,const string &constraint) {
    return resolution::satisfies_version(actual,constraint);
}

string request_key(const Machine &target, const Strings &roots, const Options &opt) {
    return target.id + "/" + join(roots, ",") + "/" +
           (opt.experiment.empty() ? "-" : opt.experiment) + "/" +
           (opt.cpp ? std::to_string(opt.cpp) : "default") + "/" +
           (opt.compiler.empty() ? "auto" : opt.compiler) +
           (opt.runtime.empty() || opt.runtime == "auto" ? "" : "/runtime/" + opt.runtime) +
           (opt.cuda_arch.empty() ? "" : "/sm/" + join(opt.cuda_arch, ",")) +
           (opt.cuda ? "/cuda" : "") + (opt.cudnn ? "/cudnn" : "") + (opt.cublas ? "/cublas" : "") +
           (opt.wasm_exports.empty() ? "" : "/exports/" + hash(Json(opt.wasm_exports).dump())) +
           (opt.wasm_simd ? "/simd128" : "") + (opt.wasm_exceptions ? "/exceptions" : "") +
           (opt.wasm_reactor ? "/reactor" : "") +
           (opt.features.empty() ? "" : "/features/" + join(opt.features, ",")) +
           (opt.channel_preview ? "/preview" : "");
}

namespace {
bool package_only_command(const Options& opt) {
    return opt.command=="add"||opt.command=="remove"||opt.command=="why"||
        opt.command=="tree"||opt.command=="plan"||opt.command=="lock"||
        opt.command=="update"||opt.command=="sync";
}
struct Resolver {
    Project &project;
    const Options &opt;
    Plan plan;
    resolution::Work work;
    Strings active;
    std::map<string, string> owners;
    std::set<string> finished;
    Json frozen = Json::object(), index = nullptr;
    mutable std::optional<Path> native_directory;
    const Path &snapshot() const {
        if (!native_directory)
            native_directory = native_snapshot(opt, true);
        return *native_directory;
    }
    UpstreamResolver upstream{project, opt, plan, frozen};
    std::map<string, Json> &mounted = upstream.mounted;
    struct External {
        string alias;
        bool native;
        string key;
        Json request;
    };
    std::vector<External> pending;
    std::vector<External> installed_pending;
    std::map<std::pair<string, string>, string> upstream_edges;

    std::set<string> top, visited;
    std::map<string, Json> selected_releases;
    using Constraints = std::map<string, Strings>;
    Constraints constraints;
    bool dev = false;
    string conflict;
    Resolver(Project &p, const Options &o, const Machine &target)
        : project(p), opt(o), plan{p.root, target, {}, {}, {}, {}} {}
    bool is_dev(const string &alias, bool native) const {
        if (native || !top.contains(alias))
            return false;
        return opt.dev_dependencies || opt.command == "test" || opt.command == "compare" ||
               (opt.command == "safety" && !opt.action.empty()) || opt.command == "coverage" ||
               opt.command == "bench" || opt.command == "fuzz" || opt.command == "change" ||
               (opt.command == "doc" && opt.doc_test);
    }
    static string scope(const string &alias, bool native) {
        return (native ? "host:" : "") + alias;
    }
    static string binding_id(const string &name, bool native) {
        return scope("cx-index:" + name, native);
    }
    // Keep a single module mode per node. Every edge is checked on visit,
    // including a second parent with different requirements in a diamond.
    std::map<string, Json> consumers;
    void remember_mode(const string &alias, bool native, const Json *parent,
                       const string &parent_alias = {}) {
        if (!parent || (!native && top.contains(alias))) return;
        const auto id = scope(alias, native);
        bool graph = false;
        if (parent->contains("native")) {
            auto inherited = consumers.find(scope(parent_alias, native));
            graph = parent->at("native").value("modules", false) ||
                    (inherited != consumers.end() && inherited->second.value("nativeGraph", false));
            if (!graph || !project.dirs.contains(alias))
                return; // Ordinary native and external binary dependencies retain their own modes.
        }
        Json requested = {{"cpp", parent->at("cpp")}, {"requires", parent->at("requires")}};
        if (graph) requested["nativeGraph"] = true;
        auto [pos, inserted] = consumers.try_emplace(id, requested);
        if (!inserted && graph && pos->second != requested)
            fail("mode", alias + ": incompatible native module graph environments");
    }
    void check_execution_model(const Json& cfg) const {
        if(!package_only_command(opt)&&cfg.contains("native")&&
           !cfg.at("buildDependencies").empty())
            fail("mode","a native source set cannot execute declared host build dependencies");
    }
    Json config(const string &alias, bool native) {
        resolution::Work::spend(work.configRequests,1,resolution::check_limit,"configuration request");
        auto key = scope(alias, native);
        if (mounted.contains(key) && mounted.at(key).contains("model")) {
            const auto &binding = mounted.at(key);
            ++work.configReuses; // Existing mounted semantic model, not a fresh package evaluation.
            auto model = binding.at("model");
            for (const auto &dep :
                 binding.at("interface").value("privateDependencies", Strings{})) {
                auto &deps = model.at("dependencies");
                if (!deps.contains(dep))
                    fail("integrity", "unknown private dependency for " + key + ": " + dep);
                model["privateDependencies"][dep] = deps.at(dep);
                deps.erase(dep);
            }
            check_execution_model(model);
            return model;
        }
        const auto before=project.evaluated.size();
        auto result=project.package(mounted.contains(key) ? key : alias, native ? host() : plan.target,
                               native ? 0 : opt.cpp, native ? "" : opt.experiment,
                               !native && top.contains(alias) ? opt.features : Strings{},
                               consumers.contains(key) ? consumers.at(key) : Json(nullptr));
        if(project.evaluated.size()==before)++work.configReuses;
        check_execution_model(result);
        return result;
    }
    Json dependencies(const Json &cfg, const string &alias, bool native) {
        auto all = cfg.at("dependencies");
        for (string field : {"privateDependencies", "devDependencies"}) {
            if (!cfg.contains(field))
                continue;
            if (field == "devDependencies" && !is_dev(alias, native))
                continue;
            for (auto &[name, range] : cfg.at(field).items()) {
                if (all.contains(name))
                    fail("dependency", "duplicate dependency role " + alias + " -> " + name);
                all[name] = range;
                if (field == "devDependencies")
                    dev = true;
            }
        }
        return all;
    }
    void gather(const string &alias, bool native, const Json *parent = nullptr,
                const string &parent_alias = {},uint64_t depth=1) {
        work.depth(depth);
        remember_mode(alias,native,parent,parent_alias);
        if (!visited.insert(scope(alias,native)).second) {
            ++work.gatherReuses;
            return;
        }
        resolution::Work::spend(work.gatheredNodes,1,resolution::node_limit,"gathered node");
        auto cfg = config(alias, native);
        auto deps = dependencies(cfg, alias, native);
        for (auto &[name, range] : deps.items()) {
            resolution::Work::spend(work.gatherEdges,1,resolution::edge_limit,"gather edge");
            auto id = scope(alias, native);
            Json request = range;
            if (mounted.contains(id) &&
                mounted.at(id).at("upstream").at("provider") == "cx-index") {
                auto &published = mounted.at(id).at("release").at("dependencies");
                if (!published.contains(name))
                    fail("registry", "missing indexed dependency " + name);
                auto &edge = published.at(name);
                if (edge.contains("vendor"))
                    continue;
                string origin_index = mounted.at(id).value("index", string{});
                const auto &upstream = mounted.at(id).at("upstream");
                if (upstream.contains("catalog") && upstream.at("catalog").is_object()) {
                    const auto adapter = upstream.at("catalog").value("adapter", Json::object());
                    if (adapter.is_object()) origin_index = adapter.value("registry", origin_index);
                }
                if (origin_index.empty()) fail("registry", "native catalog dependency has no material registry");
                request = origin_index + ":" +
                          edge.at("name").get<string>() + "@" + edge.at("version").get<string>();
            }
            if (cps::project::is_cps_dependency(request)) {
                if (mounted.contains(id))
                    fail("cps", "installed CPS references must be declared by a local project package");
                installed_pending.push_back({alias, native, name, request});
            } else if (upstream_locator(request)) {
                if (mounted.contains(id) &&
                    mounted.at(id)
                        .at("upstream")
                        .at("provenance")
                        .value("git", "")
                        .starts_with("https://") &&
                    request.is_object() && !request.value("git", "").starts_with("https://"))
                    fail("registry", "remote packages cannot refer to local repositories");
                pending.push_back({alias, native, name, request});
            } else if (range == "workspace") {
                require_member(name, alias);
                gather(name,native,&cfg,alias,depth+1);
            } else if (project.meta.at("sources").contains(name))
                gather(name,native,&cfg,alias,depth+1);
            else {
                resolution::Work::spend(work.constraintOccurrences,1,resolution::edge_limit,"constraint occurrence");
                constraints[binding_id(name,native)].push_back(range);
            }
        }
        for (auto &[name, _] : cfg.at("buildDependencies").items()) {
            resolution::Work::spend(work.gatherEdges,1,resolution::edge_limit,"gather edge");
            require_member(name,alias);
            gather(name,true,nullptr,{},depth+1);
        }
    }
    // Try retained pins first. Backtrack over complete release metadata before
    // opening source trees. A later exact transitive edge can narrow an early ^ range.
    bool solve(const Constraints &needs) {
        work.depth(selected_releases.size()+1);
        resolution::Work::spend(work.solveCalls,1,resolution::solve_limit,"solve call");
        string next;
        uint64_t copy_count=0;
        if(needs.size()>resolution::node_limit)fail("resolution-budget","dependency resolver selected binding budget exceeded (4096)");
        for (auto &[name, ranges] : needs) {
            resolution::Work::spend(work.solveBindingsExamined,1,resolution::check_limit,"solve binding");
            copy_count+=ranges.size(); // Exact number of stored constraint occurrences copied by a branch.
            if (!selected_releases.contains(name)) {
                if (next.empty() || ranges.size() > needs.at(next).size())
                    next = name;
                continue;
            }
            auto version = selected_releases.at(name).at("release").at("version").get<string>();
            for (auto &range : ranges)
                if (!work.matches(version, range)) {
                    conflict = name + " must satisfy " + join(ranges, " and ") + " (selected " +
                               version + ")";
                    return false;
                }
        }
        if (next.empty())
            return true;
        const auto &ranges = needs.at(next);
        const bool native = next.starts_with("host:");
        const string package = next.substr(next.rfind(':') + 1);
        auto accept = [&](const Json &binding) {
            auto &version = binding.at("release");
            for (auto &range : ranges)
                if (!work.matches(version.at("version"), range))
                    return false;
            resolution::Work::spend(work.constraintCopies,copy_count,resolution::copy_limit,"constraint copy");
            auto branch=needs;
            for(auto &[alias,edge]:version.at("dependencies").items()) {
                if(edge.contains("vendor"))continue;
                resolution::Work::spend(work.constraintOccurrences,1,resolution::edge_limit,"constraint occurrence");
                branch[binding_id(edge.at("name").get<string>(),native)].push_back(edge.at("version"));
            }
            selected_releases[next] = binding;
            if (solve(branch))
                return true;
            selected_releases.erase(next);
            ++work.backtracks;
            return false;
        };
        string retained;
        // Each link domain keeps its own transitive solution and lock entries.
        // An explicit scoped id updates one domain. A bare package updates both.
        if (!(opt.command == "update" && (opt.arg == package || opt.arg == next)) &&
            frozen.contains(next)) {
            auto binding = frozen.at(next).value("registry", Json(nullptr));
            if (binding.is_object()) {
                retained = binding.at("release").at("version");
                resolution::Work::spend(work.candidateChecks,1,resolution::solve_limit,"candidate");
                if (accept(binding))
                    return true;
            }
        }
        if (!opt.locked) {
            if(index.is_null()) {
                index=native_index(snapshot(),&work);
                ++work.indexReads;
            }
            const auto &entries = index.at("packages");
            if (entries.contains(package)) {
                const auto &record = entries.at(package);
                auto &releases = record.at("versions");
                for (auto it = releases.rbegin(); it != releases.rend(); ++it) {
                    resolution::Work::spend(work.candidateChecks,1,resolution::solve_limit,"candidate");
                    if (it->value("yanked", false) || it->at("version") == retained)
                        continue;
                    if (accept({{"index", "cx-index"},
                                {"owner", record.at("owner")},
                                {"release", *it}}))
                        return true;
                }
            }
        }
        if (conflict.empty())
            conflict = next + " has no " + (opt.locked ? "locked " : "") + "release satisfying " +
                       join(ranges, " and ");
        return false;
    }
    bool resolve(const Strings &selected) {
        top.insert(selected.begin(), selected.end());
        for (auto &key : selected)
            gather(key, false);
        read_lock(selected);
        for (const auto& edge : installed_pending) {
            const auto parent = scope(edge.alias, edge.native);
            const auto alias = "cps:" + edge.alias + ":" + edge.key;
            const auto id = scope(alias, edge.native);
            const auto cfg = config(edge.alias, edge.native);
            auto node = cps_dependency_node(id, edge.request, project.dirs.at(edge.alias),
                edge.native ? host() : plan.target, cfg, opt, frozen.value(id, Json{}));
            resolution::Work::spend(work.visitedNodes,1,resolution::node_limit,"visited node");
            plan.nodes[id] = std::move(node);
            finished.insert(id);
            plan.order.push_back(id);
            upstream_edges[{parent, edge.key}] = alias;
        }
        for (size_t i = 0; i < pending.size(); ++i) {
            if (i >= 4096)
                fail("registry", "upstream dependency graph exceeds 4096 edges");
            auto [parent, native, key, request] = pending[i];
            auto cfg = config(parent, native);
            auto package = upstream.mount(key, request, native, cfg);
            upstream_edges[{scope(parent, native), key}] = package;
            if (!package.empty())
                gather(package, native, &cfg, parent);
        }
        if (solve(constraints))
            return true;
        if (opt.locked)
            fail("locked",
                 conflict + ". Run cx lock with the same package, feature and --dev selection.");
        if (opt.command == "plan" || opt.command == "tree") {
            plan.issues.push_back(conflict);
            return false;
        }
        fail("version", conflict);
    }

    void read_lock(const Strings &selected) {
        const auto key=request_key(plan.target,selected,opt)+(dev?"/dev":"");
        plan.lock_request=key;
        auto doc=read_project_lock_context(plan.root);
        if(!doc) {
            if(opt.locked)fail("locked","missing lock entry "+key+". Run 'cx lock' with the same selection.");
            return;
        }
        std::map<string,string> root_sources;
        for(const auto& alias:selected)
            root_sources.emplace(alias,u8(project.dirs.at(alias).lexically_relative(plan.root)));
        auto entry=select_project_lock(*doc,key,selected,root_sources,opt.locked);
        if(!entry)fail(entry.error().code,entry.error().message);
        if(*entry) {
            plan.selected_lock_packages=(**entry).at("packages");
            // The snapshot still describes the preceding real lock even
            // when an explicit full update does not freeze its choices.
            if(!(opt.command=="update" && opt.arg.empty() && !opt.locked))
                frozen=plan.selected_lock_packages;
        }
    }

    string mount(const string &name, const string &range, bool native) {
        string alias = "cx-index:" + name;
        auto id = scope(alias, native);
        if (mounted.contains(id)) {
            string version = mounted.at(id).at("release").at("version");
            ++work.mountReuses;
            if (!work.matches(version, range))
                fail("version",
                     "conflicting requirements for " + name + ": " + version + " and " + range);
            return alias;
        }
        auto binding = selected_releases.at(id);
        const auto &release = binding.at("release");
        Path dir;
        try {
            dir = release.at("source").contains("git")
                      ? native_git_source(plan, opt, release)
                      : native_source(plan.root, release, opt.offline, snapshot());
        } catch (const internal::Failure &e) {
            if (opt.command != "plan" || e.code != "source")
                throw;
            if (!plan.missing_sources.contains(id)) {
                plan.issues.push_back(e.what());
                plan.missing_sources[id] = release;
            }
            return {};
        }
        if (project.dirs.contains(id) && project.dirs.at(id) != dir)
            fail("version", "incompatible locations for " + id + " in one plan");
        project.dirs[id] = dir;
        mounted.emplace(id, binding);
        ++work.mounts;
        return alias;
    }

    string visit(const string &alias, bool native) {
        string id = (native ? "host:" : "") + alias;
        if (finished.contains(id)) {
            ++work.visitReuses;
            return id;
        }
        if (auto it = std::find(active.begin(), active.end(), id); it != active.end()) {
            Strings cycle(it, active.end());
            cycle.push_back(id);
            fail("cycle", "package dependency cycle: " + join(cycle, " -> "));
        }
        work.depth(active.size()+1);
        resolution::Work::spend(work.visitedNodes,1,resolution::node_limit,"visited node");
        active.push_back(id);
        auto cfg = config(alias, native);
        auto deps = dependencies(cfg, alias, native);
        auto &n = plan.nodes[id];
        n = {id, alias, project.dirs.at(mounted.contains(id) ? id : alias), native, cfg, {}, {}};
        string name = cfg.at("name");
        if (mounted.contains(id)) {
            n.registry = mounted.at(id);
            const auto &r = n.registry.at("release");
            if ((n.registry.contains("upstream") ? n.registry.at("upstream").at("name") != name
                                                 : "cx-index:" + name != alias) ||
                cfg.at("version") != r.at("version") ||
                cfg.value("exports", Strings{}) != r.at("exports").get<Strings>() ||
                !cfg.at("buildDependencies").empty() || !cfg.at("generate").empty())
                fail("index", "indexed identity or interface disagrees with " + alias);
            if ((!n.registry.contains("upstream") ||
                 n.registry.at("upstream").at("provider") == "cx-index") &&
                deps.size() != r.at("dependencies").size())
                fail("index", "dependency metadata does not cover this platform for " + alias);
        }
        select_cpp2(n);
        auto identity = (native ? "host:" : "target:") + name;
        if (owners.contains(identity) && owners[identity] != id)
            fail("identity", name + " is declared by both " + id + " and " + owners.at(identity));
        owners[identity] = id;
        for (const auto &[key, dep] : deps.items()) {
            resolution::Work::spend(work.visitEdgesExamined,1,resolution::edge_limit,"visit edge");
            string provider = key;
            bool external = upstream_edges.contains({id, key});
            if (n.registry.is_object() &&
                n.registry.at("release").at("dependencies").contains(key) &&
                n.registry.at("release").at("dependencies").at(key).contains("vendor")) {
                provider = restore_vendor(
                    upstream, n, key, n.registry.at("release").at("dependencies").at(key), native);
            } else if (external)
                provider = upstream_edges.at({id, key});
            else if (!n.registry.is_null() && !n.registry.contains("upstream")) {
                const auto &pinned = n.registry.at("release").at("dependencies");
                if (!pinned.contains(key))
                    fail("index", "unrecorded dependency " + alias + " -> " + key);
                const auto &record = pinned.at(key);
                provider = mount(record.at("name"), record.at("version"), native);
            } else if (dep == "workspace")
                require_member(key, id);
            else if (!project.meta.at("sources").contains(key))
                provider = mount(key, dep.get<string>(), native);
            if (provider.empty())
                continue;
            remember_mode(provider, native, &cfg, alias);
            auto child = visit(provider, native);
            if (external && n.cfg.contains("native") && n.cfg.at("native").contains("linkOrder")) {
                for (auto &link : n.cfg["native"]["linkOrder"])
                    if (link == key)
                        link = child;
            }
            auto &resolved = plan.nodes.at(child);
            const auto &other = resolved.cfg;
            if (cfg.contains("origins") && cfg.at("origins").contains(key)) {
                string origin = cfg.at("origins").at(key);
                if (!resolved.registry.is_object())
                    fail("binding", "origin " + origin + " requires a registered library");
                if (!resolved.registry.contains("bindings") ||
                    !resolved.registry.at("bindings").contains(origin)) {
                    if (opt.locked)
                        fail("locked", "missing registry binding for " + origin);
                    if(index.is_null()) {
                        index=native_index(snapshot(),&work);
                        ++work.indexReads;
                    }
                    resolved.registry["bindings"][origin] = origin_binding(index, origin);
                }
                auto &binding = resolved.registry.at("bindings").at(origin);
                if (binding.at("package") != other.at("name") ||
                    binding.at("version") != other.at("version") ||
                    binding.at("sourceSha256") !=
                        resolved.registry.at("release").at("source").at("sha256"))
                    fail("integrity", "bound source or version does not match " + origin);
            }
            if (!cps::project::is_cps_dependency(dep) && !upstream_locator(dep) && dep != "workspace" &&
                (other.at("name") != key || !work.matches(other.at("version"),dep.get<string>())))
                fail("version", id + " needs " + key + " " + dep.get<string>() + " but sources." +
                                    key + " supplies " + other.at("name").get<string>() + " " +
                                    other.at("version").get<string>());
            if (!installed_cps(resolved) && !resolved.registry.contains("model") &&
                other.contains("native") != cfg.contains("native"))
                fail("mode", "cannot implicitly mix legacy sources with module packages");
            if (!installed_cps(resolved) && !resolved.registry.contains("model") && !cfg.contains("native") &&
                (other.at("cpp") != cfg.at("cpp") || other.at("requires") != cfg.at("requires")))
                fail("mode",
                     id + " and " + child +
                         " need the same C++ mode and language features for module imports");
            const bool is_dev_edge=cfg.contains("devDependencies")&&cfg.at("devDependencies").contains(key);
            const bool is_private=cfg.contains("privateDependencies")&&cfg.at("privateDependencies").contains(key);
            record_edge(id,child,key,is_dev_edge?"dev":is_private?"private":"dependency",dep);
            if (is_dev_edge) {
                n.dev_deps.push_back(child);
            } else {
                if (cfg.contains("privateDependencies") &&
                    cfg.at("privateDependencies").contains(key))
                    n.private_deps.push_back(child);
                n.deps.push_back(child);
            }
        }
        for (const auto &[key, request] : cfg.at("buildDependencies").items()) {
            resolution::Work::spend(work.visitEdgesExamined,1,resolution::edge_limit,"visit edge");
            require_member(key,id);
            auto child=visit(key,true);
            record_edge(id,child,key,"tool",request);
            n.tools.push_back(child);
        }
        std::set<string> outputs, modules;
        for (const auto &[label, g] : cfg.at("generate").items()) {
            string key = g.at("tool");
            if (!cfg.at("buildDependencies").contains(key))
                fail("generator", id + ".generate." + label + " needs buildDependencies." + key);
            for (const auto &input : g.at("inputs"))
                local(n.dir, input, "generate." + label + ".inputs");
            if (!outputs.insert(g.at("output")).second || !modules.insert(g.at("provides")).second)
                fail("generator", id + ".generate has a duplicate output path or module");
        }
        active.pop_back();
        finished.insert(id);
        plan.order.push_back(id);
        return id;
    }
    void record_edge(const string& from,const string& to,const string& alias,const char* role,const Json& request) {
        resolution::Work::spend(work.dependencyEdges,1,resolution::edge_limit,"selected dependency edge");
        plan.dependency_edges.push_back({{"from",from},{"to",to},{"alias",alias},{"role",role},
            {"constraint",request},{"selectedVersion",plan.nodes.at(to).cfg.at("version")}});
    }
    void require_member(const string &key, const string &parent) const {
        if (!project.meta.at("workspace").at("members").contains(key))
            fail("member", parent + " refers to missing workspace member '" + key + "'");
    }
};
} // namespace

std::vector<Plan> plans(Project &project, const Options &opt) {
    std::vector<Plan> result;
    auto add = [&](const Machine &target, Strings selected) {
        // A target can pick a different release of the same logical package.
        // Its mounted sources and evaluated manifests must stay local to that plan.
        Project context = project;
        Resolver solver(context,opt,target);
        std::set<string> unique;
        for(const auto& alias:selected) {
            if(!unique.insert(alias).second)fail("member","duplicate selection: "+alias);
        }
        if (!solver.resolve(selected)) {
            solver.plan.roots=selected;
            solver.plan.resolver_work=solver.work.report();
            result.push_back(std::move(solver.plan));
            return;
        }
        // An upstream package may be inspected and pinned by a different host
        // before the target compiler is installed. Executable plans still need it.
        const bool packages_only=package_only_command(opt);
        if (!packages_only && !target_installed(target.id))
            solver.plan.issues.push_back("no native executor for " + target.id + " on " +
                                         host().id);
        for (const auto &alias : selected) {
            solver.plan.roots.push_back(solver.visit(alias, false));
        }
        if (opt.command == "update" && !opt.arg.empty()) {
            bool scoped = opt.arg.starts_with("cx-index:") || opt.arg.starts_with("host:cx-index:");
            auto id = scoped ? opt.arg : "cx-index:" + opt.arg;
            bool known = false;
            for (auto &[node, n] : solver.plan.nodes)
                if (n.registry.contains("upstream") &&
                    (node == opt.arg || n.cfg.at("name") == opt.arg ||
                     n.registry.at("upstream").value("alias", "") == opt.arg))
                    known = true;
            if (!known && !solver.plan.nodes.contains(id) &&
                (scoped || !solver.plan.nodes.contains("host:" + id)))
                fail("update", "no resolved dependency " + id);
        }
        if (opt.locked && solver.plan.missing_sources.empty() &&
            solver.plan.selected_lock_packages != lock_packages(solver.plan))
            fail("locked", "missing or stale package configuration for " + target.id +
                               ". Run cx lock for this selection.");
        solver.plan.resolver_work=solver.work.report();
        result.push_back(std::move(solver.plan));
    };
    if (opt.all_targets) {
        const auto &matrix = project.meta.at("release");
        if (matrix.empty())
            fail("release", "no release matrix in this workspace");
        for (const auto &[target, apps] : matrix.items()) {
            auto platform = machine(target);
            auto selected = apps.get<Strings>();
            try {
                add(platform, selected);
            } catch (const internal::Failure &e) {
                Plan blocked{project.root, platform, selected, {}, {}, {e.code + ": " + e.what()}};
                result.push_back(std::move(blocked));
            }
        }
    } else {
        Strings roots;
        if (opt.workspace) {
            for (const auto &[member, _] : project.meta.at("workspace").at("members").items())
                roots.push_back(member);
        } else
            roots.push_back(opt.selector.empty() ? project.current : opt.selector);
        add(opt.target.empty() ? host() : machine(opt.target), roots);
    }
    return result;
}
Json Plan::data() const {
    Json packages = Json::object();
    for (const auto &[id, n] : nodes) {
        packages[id] = {
            {"role", n.is_host ? "host" : "target"},
            {"path", n.registry.is_null() ? u8(n.dir.lexically_relative(root)) : n.alias},
            {"registry", n.registry},
            {"config", n.cfg},
            {"dependencies", n.deps},
            {"buildDependencies", n.tools},
            {"devDependencies", n.dev_deps},
            {"privateDependencies", n.private_deps}};
    }
    return {{"target", target.id}, {"host", host().id},    {"roots", roots},
            {"order", order},      {"packages", packages}, {"blockers", issues}, {"resolverWork",resolver_work}};
}
int show(const Plan &plan, const Options &opt) {
    if(opt.command=="why" && (opt.arg=="rebuild" || opt.arg=="slow")){
        explain_build(plan.root,opt);return 0;
    }
    if(opt.command=="tree" || opt.command=="why"){
        const auto graph=dependency_graph(plan,opt);
        if(graph.at("status")=="blocked"){
            for(const auto& issue:plan.issues)std::cout << "  ! " << issue << "\n";
            if(!plan.missing_sources.empty())std::cout << "  ! selected source material unavailable\n";
            return 1;
        }
        if(opt.command=="why"){
            for(const auto& path:graph.at("paths"))std::cout << join(path.get<Strings>()," -> ") << "\n";
            if(graph.at("truncated")==true)std::cout << "  ! dependency paths truncated\n";
        }else{
            for(const auto& id:plan.order){
                const auto& n=plan.nodes.at(id);
                std::cout << id << "  " << n.cfg.at("name").get<string>() << "@" << n.cfg.at("version").get<string>() << "\n";
            }
            for(const auto& edge:graph.at("edges"))
                std::cout << "  " << edge.at("from").get<string>() << " -> " << edge.at("to").get<string>()
                     << " (" << edge.at("role").get<string>() << ", " << edge.at("alias").get<string>() << ")\n";
        }
        return 0;
    }
    std::cout << plan.target.id << "  " << join(plan.roots,", ") << "\n";
    for(const auto& id:plan.order){
        const auto& n=plan.nodes.at(id);
        std::cout << "  " << (n.is_host?"host    ":"target  ") << n.alias << "  "
             << n.cfg.at("name").get<string>() << "@" << n.cfg.at("version").get<string>()
             << "  C++" << n.cfg.at("cpp").dump() << "\n";
        for(const auto& [_,g]:n.cfg.at("generate").items())
            std::cout << "            host:" << g.at("tool").get<string>() << " -> "
                 << g.at("provides").get<string>() << "  (requires --allow-tools)\n";
    }
    if(opt.command=="plan"){
        const auto preview=plan_preview(plan,opt,ToolDiscovery::deferred);
        std::cout << "  " << preview.at("tasks").size() << " planned steps, " << preview.at("inputs").size()
             << " declared inputs\n";
        for(const auto& item:preview.at("permissions"))
            std::cout << "  permission  " << item.value("flag","") << "  " << item.value("step","") << "\n";
        for(const auto& item:preview.at("blockers"))std::cout << "  ! " << item.get<string>() << "\n";
        return preview.at("status")=="blocked"?1:0;
    }
    for(const auto& issue:plan.issues)std::cout << "  ! " << issue << "\n";
    return !plan.issues.empty() || !plan.missing_sources.empty();
}

Json lock_packages(const Plan &plan) {
    auto edge_list=[](const Strings& values) {
        Strings result;
        std::set<string> unique;
        for(const auto& id:values)if(unique.insert(id).second)result.push_back(id);
        return result;
    };
    Json packages = Json::object();
    for (const auto &[id, n] : plan.nodes) {
        auto cfg = n.cfg;
        cfg.erase("scenarios");
        if (n.dev_deps.empty())
            cfg.erase("devDependencies");
        packages[id] = {
            {"source", n.registry.is_null() ? u8(n.dir.lexically_relative(plan.root)) : n.alias},
            {"registry", n.registry},
            {"editable", n.registry.is_null()},
            {"config", cfg},
            {"role", n.is_host ? "host" : "target"},
            {"edges", {{"dependencies",edge_list(n.deps)},
                       {"devDependencies",edge_list(n.dev_deps)},
                       {"tools",edge_list(n.tools)},
                       {"privateDependencies",edge_list(n.private_deps)}}}};
        if (installed_cps(n)) {
            packages[id]["provider"] = "cps";
            packages[id]["editable"] = false;
            packages[id]["source"] = n.cfg.at("installedCps").at("descriptor");
        }
    }
    return packages;
}
static void write_lock(const Plan &plan, const Compiler *compiler, const Options &opt) {
    Path file = plan.root / "cx.lock";
    if (fs::is_symlink(file) || !inside(plan.root, file))
        fail("lock", "cx.lock must be a local regular file");
    auto existing=read_project_lock_context(plan.root);
    Json lock=existing?std::move(*existing):Json{{"format",1},{"requests",Json::object()}};
    Json packages = lock_packages(plan);
    bool dev = std::any_of(plan.nodes.begin(), plan.nodes.end(),
                           [](const auto &item) { return !item.second.dev_deps.empty(); });
    auto key = request_key(plan.target, plan.roots, opt) + (dev ? "/dev" : "");
    std::map<string,string> root_sources;
    for(const auto& root:plan.roots)
        root_sources.emplace(root,u8(plan.nodes.at(root).dir.lexically_relative(plan.root)));
    auto selected=select_project_lock(lock,key,plan.roots,root_sources,opt.locked);
    if(!selected)fail(selected.error().code,selected.error().message);
    if(plan.lock_request==key) {
        const Json current_packages=*selected?(**selected).at("packages"):Json(nullptr);
        if(current_packages!=plan.selected_lock_packages)
            fail("locked","selected lock context changed while resolving "+key);
    }
    Json current = {{"manifest", "toml/1.0"},
                    {"schema", project_lock_schema},
                    {"resolver", 2},
                    {"packages", packages},
                    {"roots", plan.roots}};
    if (compiler) {
        current["compiler"] = compiler->data();
        if (compiler->generator)
            current["hostCompiler"] = compiler->generator->data();
    } else {
        // Never present a source-only lock as a verified build lock.
        current["packageOnly"] = true;
    }
    auto trim_compilers = [](Json &record) {
        const auto &items = record.at("packages");
        if (!std::any_of(items.begin(), items.end(),
                         [](const Json &item) { return item.at("role") == "host"; }))
            record.erase("hostCompiler");
    };
    auto &entries = lock.at("requests");
    if (opt.locked) {
        if (entries.contains(key) && entries.at(key) == current)
            return;
        fail("locked",
             "missing or stale lock entry " + key + ". Run 'cx lock' with the same selection.");
    }
    bool changed = false;
    auto remember = [&](const string &id, const Json &value) {
        if (entries.contains(id) && entries.at(id) == value)
            return;
        auto checked=validate_project_lock_graph(value.at("packages"),value.at("roots").get<Strings>());
        if(!checked)fail(checked.error().code,checked.error().message);
        if(!entries.contains(id) && entries.size()>=project_lock_context_limit)
            fail("lock","cx.lock exceeds its context budget");
        entries[id] = value;
        changed = true;
    };
    remember(key, current);
    // A solved workspace also pins each selected member. Retain the release
    // chosen by the full solver, but trim unrelated packages and dev-only edges.
    if (plan.roots.size() > 1 || opt.workspace || dev)
        for (const auto &root : plan.roots) {
            auto project = [&](bool with_dev) {
                Json scoped = Json::object();
                std::function<void(const string &)> visit = [&](const string &id) {
                    if (scoped.contains(id))
                        return;
                    const auto &node = plan.nodes.at(id);
                    scoped[id] = packages.at(id);
                    if (id != root || !with_dev) {
                        scoped[id]["config"].erase("devDependencies");
                        scoped[id]["edges"]["devDependencies"]=Json::array();
                    }
                    for (auto &child : node.deps)
                        visit(child);
                    for (auto &child : node.tools)
                        visit(child);
                    if (id == root && with_dev)
                        for (auto &child : node.dev_deps)
                            visit(child);
                };
                visit(root);
                Json scoped_entry = current;
                scoped_entry["roots"] = Json::array({root});
                scoped_entry["packages"] = std::move(scoped);
                trim_compilers(scoped_entry);
                auto member = request_key(plan.target, {root}, opt) + (with_dev ? "/dev" : "");
                remember(member, scoped_entry);
            };
            project(false);
            if (!plan.nodes.at(root).dev_deps.empty())
                project(true);
        }
    if (dev && plan.roots.size() > 1) {
        auto production = current;
        auto closure = Json::object();
        for (const auto &root : plan.roots) {
            auto request = request_key(plan.target, {root}, opt);
            for (auto &[id, record] : entries.at(request).at("packages").items())
                closure[id] = record;
        }
        production["packages"] = std::move(closure);
        trim_compilers(production);
        remember(request_key(plan.target, plan.roots, opt), production);
    }
    if (!changed)
        return;
    auto bytes=lock.dump(2)+"\n";
    if(bytes.size()>project_lock_byte_limit)
        fail("lock","cx.lock exceeds its byte budget");
    write(file,bytes);
    std::cerr << "  Locked  " << key << (compiler ? "" : " (packages only)") << "\n";
}
void update_package_lock(const Plan &plan, const Options &opt) { write_lock(plan, nullptr, opt); }
void update_lock(const Plan &plan, const Compiler &compiler, const Options &opt) {
    write_lock(plan, &compiler, opt);
}
} // namespace cx
