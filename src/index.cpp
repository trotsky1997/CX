#include "vendor.hpp"
#include <iostream>
#include "dependency_resolution_work.hpp"
#include <fstream>
#include <algorithm>
#include <array>
#include <charconv>
#include <regex>
#include <set>

namespace cx {
namespace {
using Triple = std::array<uint32_t, 3>;
Triple version_number(const string& value) {
    try {return resolution::parse_version(value);}
    catch(const internal::Failure&) {fail("index","expected bounded x.y.z, got "+value);}
}
void identifier(const string &s) {
    static const std::regex pattern("^[a-z][a-zA-Z0-9_-]{0,62}$");
    if (s.empty()||s.size()>63||!std::regex_match(s, pattern))
        fail("index", "invalid name: " + s);
}
void validate(const Json &index,resolution::Work* work=nullptr) {
    if (!index.is_object() || index.at("format") != "cx-index/1" ||
        !index.at("packages").is_object())
        fail("index", "expected a cx-index/1 document");
    constexpr uint64_t index_releases=65536,index_edges=262144,index_binding_checks=1048576;
    uint64_t release_count=0,edge_count=0,binding_checks=0,walk_visits=0;
    auto spend=[](uint64_t& n,uint64_t cap,const char* kind) {
        if(n>=cap)fail("index",string("native index ")+kind+" budget exceeded ("+std::to_string(cap)+")");
        ++n;
    };
    std::map<string, Strings> edges;
    std::set<string> names;
    static const std::regex digest("^[0-9a-f]{64}$");
    static const std::regex segment(R"(^[a-zA-Z0-9_+.-]+$)");
    for (const auto &[name, pkg] : index.at("packages").items()) {
        identifier(name);
        identifier(pkg.at("owner"));
        if (!pkg.at("versions").is_array() || pkg.at("versions").empty())
            fail("index", name + " has no release records");
        Triple last{};
        bool first = true;
        for (const auto &release : pkg.at("versions")) {
            spend(release_count,index_releases,"release");
            string version = release.at("version");
            auto number = version_number(version);
            if (!first && number <= last)
                fail("index", "duplicate or unordered versions of " + name);
            first = false;
            last = number;
            string id = name + "@" + version;
            names.insert(id);
            (void)machine(release.at("metadataTarget"));
            if (release.at("cpp") != 23 && release.at("cpp") != 26 && release.at("cpp") != 29)
                fail("index", "unsupported C++ mode for " + id);
            const auto &source = release.at("source");
            identifier(source.at("project"));
            string rel = source.at("path"), sha = source.at("sha256");
            if (rel.empty() || path(rel).has_root_path() || rel.find('\\') != string::npos)
                fail("index", "invalid relative path in " + id);
            for (const auto &part : path(rel))
                if (part == ".." || (part == "." && rel != ".") ||
                    !std::regex_match(u8(part), segment))
                    fail("index", "invalid source directory in " + id);
            if (!std::regex_match(sha, digest))
                fail("index", "invalid source digest for " + id);
            if (source.contains("git") || source.contains("commit")) {
                static const std::regex oid("^([0-9a-f]{40}|[0-9a-f]{64})$");
                auto url = source.value("git", "");
                if (url.empty() || url.size() > 2048 || url.contains('@') || url.contains('?') ||
                    !std::regex_match(source.value("commit", ""), oid))
                    fail("index", "Git source needs its repository and a full commit for " + id);
            }
            if (!release.at("exports").is_array() || release.at("exports").empty())
                fail("index", "no exported modules for " + id);
            for (const auto &mod : release.at("exports"))
                if (!mod.is_string())
                    fail("index", "invalid export in " + id);
            if (release.contains("yanked") && !release.at("yanked").is_boolean())
                fail("index", "invalid yanked flag in " + id);
            if (!release.at("dependencies").is_object())
                fail("index", "invalid dependencies for " + id);
            for (const auto &[alias, dep] : release.at("dependencies").items()) {
                spend(edge_count,index_edges,"dependency");
                if (dep.contains("vendor")) {
                    (void)coordinate("vendor:" + alias);
                    validate_vendor(dep);
                    continue;
                }
                identifier(alias);
                string key = dep.at("name");
                string v = dep.at("version");
                identifier(key);
                version_number(v);
                edges[id].push_back(key + "@" + v);
            }
        }
    }
    std::set<string> visiting, visited;
    auto visit = [&](auto &&self,const string& id,uint64_t depth)->void {
        ++walk_visits;
        if(depth>resolution::depth_limit)fail("index","native index dependency depth budget exceeded (128)");
        if (visited.contains(id))
            return;
        if (!visiting.insert(id).second)
            fail("index", "dependency cycle in " + id);
        for (const auto &dep : edges[id]) {
            if (!names.contains(dep))
                fail("index", id + " needs missing entry " + dep);
            self(self,dep,depth+1);
        }
        visiting.erase(id);
        visited.insert(id);
    };
    for (const auto &id : names)
        visit(visit,id,1);
    if (index.contains("bindings")) {
        if (!index.at("bindings").is_object())
            fail("binding", "expected a binding map");
        for (auto &[key, b] : index.at("bindings").items()) {
            auto &record = b.at("catalog");
            auto expected = record.at("registry").get<string>() + ":" +
                            record.at("name").get<string>() + "@" +
                            record.at("version").get<string>();
            auto name = b.at("package").get<string>(), ver = b.at("version").get<string>();
            if (key != expected || !names.contains(name + "@" + ver))
                fail("binding", "invalid registry mapping for " + key);
            for(auto &v:index.at("packages").at(name).at("versions")) {
                spend(binding_checks,index_binding_checks,"binding lookup");
                if(v.at("version")==ver&&v.at("source").at("sha256")!=b.at("sourceSha256"))
                    fail("binding","source digest disagrees for "+key);
            }
        }
    }
    if(work) {
        work->indexReleaseChecks+=release_count;
        work->indexDependencyChecks+=edge_count;
        work->indexBindingChecks+=binding_checks;
        work->indexWalkVisits+=walk_visits;
    }
}
} // namespace

void validate_index(const Json &document) { validate(document); }
int link_index(const Options &o, const Path &root, const Json &metadata, const string &name,
               Json &report) {
    identifier(name);
    identifier(o.owner);
    Json release = metadata;
    release.erase("name");
    auto file = root / "index.json";
    if (fs::is_symlink(file))
        fail("path", "refusing to edit symlinked index");
    auto doc = native_index(root);
    auto before = file_hash(file);
    string version = release.at("version");
    auto &pkg = doc["packages"][name];
    if (pkg.is_null())
        pkg = {{"owner", o.owner}, {"versions", Json::array()}};
    if (pkg.at("owner") != o.owner)
        fail("owner", name + " belongs to " + pkg.at("owner").get<string>());
    for (auto &[key, range] : release["dependencies"].items()) {
        if (!range.is_string() || !doc.at("packages").contains(key))
            fail("dependency", "link registered dependencies first: " + key);
        string chosen;
        for (auto &entry : doc.at("packages").at(key).at("versions"))
            if (!entry.value("yanked", false) && satisfies(entry.at("version"), range))
                chosen = entry.at("version");
        if (chosen.empty())
            fail("version", "cannot pin " + key + " for " + name);
        range = {{"name", key}, {"version", chosen}};
    }
    auto &versions = pkg["versions"];
    bool added = true;
    for (auto &record : versions)
        if (record.at("version") == version) {
            if (record != release)
                fail("immutable", name + "@" + version + " already refers to a different release");
            added = false;
        }
    if (added)
        versions.push_back(release);
    std::sort(versions.begin(), versions.end(), [](const Json &a, const Json &b) {
        return version_number(a.at("version")) < version_number(b.at("version"));
    });
    validate(doc);
    if (added && !o.dry) {
        if (file_hash(file) != before)
            fail("stale", "registry changed while preparing link");
        write(file, doc.dump(2) + "\n");
    }
    report["package"] = name;
    report["version"] = version;
    report["source"] = release.at("source");
    report["changed"] = added;
    report["indexId"] = hash(doc.dump());
    return 0;
}
string source_digest(const Path &dir) {
    Json digests = Json::object();
    auto take = [&](const fs::directory_entry &f) {
        if (fs::is_symlink(f.path()) || !f.is_regular_file() || !inside(dir, f.path()))
            fail("index", "cannot index non-local file " + u8(f.path()));
        digests[u8(f.path().lexically_relative(dir))] = file_hash(f.path());
    };
    for (const auto &f : fs::directory_iterator(dir)) {
        string n = u8(f.path().filename());
        if (package_metadata(n))
            take(f);
    }
    auto src = dir / "src";
    if (!fs::is_directory(src) || fs::is_symlink(src))
        fail("index", "missing regular src directory in " + u8(dir));
    for (const auto &f : fs::recursive_directory_iterator(src)) {
        if (fs::is_symlink(f.path()))
            fail("index", "symlink in src: " + u8(f.path()));
        if (!f.is_directory())
            take(f);
    }
    return hash(digests.dump());
}

Json native_index(const Path &directory,resolution::Work* work) {
    auto root = directory;
    if (root.empty())
        root = env("CX_INDEX").empty() ? this_exe().parent_path().parent_path() / "cx-index"
                                       : path(env("CX_INDEX"));
    auto file = local(fs::absolute(root), "index.json", "cx-index");
    if (!fs::is_regular_file(file))
        fail("index", "no cx-index at " + u8(file));
    if (fs::file_size(file) > 32 * 1024 * 1024)
        fail("index", "index.json exceeds 32 MiB");
    try {
        // Keep the actual read bounded even if the file grows after size preflight.
        std::ifstream stream(file,std::ios::binary);
        if(!stream)fail("index","cannot open "+u8(file));
        string bytes;
        char chunk[8192];
        constexpr size_t byte_limit=32u*1024u*1024u;
        while(stream) {
            stream.read(chunk,sizeof(chunk));
            const auto n=static_cast<size_t>(stream.gcount());
            if(n>byte_limit-bytes.size())fail("index","index.json exceeds 32 MiB");
            bytes.append(chunk,n);
        }
        if(stream.bad()||!stream.eof())fail("index","cannot read "+u8(file));
        if(work)work->indexBytes+=bytes.size();
        auto doc=Json::parse(bytes);
        validate(doc,work);
        return doc;
    } catch (const Json::exception &e) {
        fail("index", u8(file) + ": " + e.what());
    }
}

Json origin_binding(const Json &index, const string &requested) {
    if (!index.contains("bindings"))
        fail("binding",
             "no installed package adapters. Register a checked library with cx index bind");
    const auto &records = index.at("bindings");
    Json result;
    for (auto &[id, record] : records.items()) {
        if (requested != id && !(id.starts_with(requested + "@") && !requested.contains('@')))
            continue;
        const auto &release =
            index.at("packages").at(record.at("package").get<string>()).at("versions");
        for (auto &version : release) {
            if (version.at("version") != record.at("version") || version.value("yanked", false))
                continue;
            if (version.at("source").at("sha256") != record.at("sourceSha256"))
                fail("integrity", "registry binding no longer matches " + id);
            if (result.is_null() ||
                version_number(result.at("version")) < version_number(record.at("version"))) {
                result = record;
                result["origin"] = id;
            }
        }
    }
    if (result.is_null())
        fail("binding", "no active CX adapter for " + requested +
                            ". Use cx info to inspect the package and cx index bind to associate "
                            "an audited interface");
    return result;
}
int edit_index(const Options &opt) {
    if (opt.source.empty() || opt.index_dir.empty() || opt.owner.empty())
        fail("index", "provide a release, --index-dir and --owner");
    auto root = fs::canonical(path(opt.index_dir));
    auto file = root / "index.json";
    if (fs::is_symlink(file))
        fail("index", "refusing to replace a symlinked index");
    Lock lock(root / ".cx-index.lock");
    auto index = native_index(root);
    auto spec = opt.arg == "bind" ? opt.with : opt.source;
    auto pos = spec.find('@');
    if (pos == string::npos)
        fail("index", "select an exact CX package as NAME@VERSION");
    auto name = spec.substr(0, pos), version = spec.substr(pos + 1);
    identifier(name);
    version_number(version);
    if (!index.at("packages").contains(name))
        fail("index", "unknown CX package " + name);
    auto &package = index.at("packages").at(name);
    if (package.at("owner") != opt.owner)
        fail("owner", "expected owner " + package.at("owner").get<string>());
    Json *release = nullptr;
    for (auto &r : package.at("versions"))
        if (r.at("version") == version)
            release = &r;
    if (!release)
        fail("index", "unknown release " + spec);
    Json update;
    if (opt.arg == "yank") {
        if (trim(opt.expected).empty())
            fail("index", "withdrawing a release requires --reason");
        if (release->value("yanked", false))
            fail("immutable", "this version was already withdrawn");
        (*release)["yanked"] = true;
        (*release)["withdrawalReason"] = trim(opt.expected);
        update = *release;
    } else {
        if (release->value("yanked", false))
            fail("binding", "cannot bind a withdrawn release");
        auto colon = opt.source.find(':'), at = opt.source.rfind('@');
        if (colon == string::npos || at == string::npos || colon >= at)
            fail("binding", "use REGISTRY:NAME@VERSION");
        string registry = opt.source.substr(0, colon),
               alias = opt.source.substr(colon + 1, at - colon - 1),
               rev = opt.source.substr(at + 1);
        auto record = registry_record(registry, alias, rev, path(opt.label));
        update = {{"package", name},
                  {"version", version},
                  {"sourceSha256", release->at("source").at("sha256")},
                  {"catalog", record}};
        auto &bindings = index["bindings"];
        if (bindings.contains(opt.source) && bindings.at(opt.source) != update)
            fail("immutable", "cannot silently replace an existing binding");
        bindings[opt.source] = update;
    }
    validate(index);
    if (!opt.dry)
        write(file, index.dump(2) + "\n");
    std::cout << update.dump(2) << "\n";
    return 0;
}
namespace {
void install_snapshot(const Path &base, const Path &from, const Json &source) {
    const string expected = source.at("sha256");
    const auto relative = "sources/" + source.at("project").get<string>() + "/sha256/" + expected;
    const auto dest = local(base, relative, "published sources");
    if (fs::is_symlink(base / path(relative)) ||
        dest.lexically_normal() != (base / path(relative)).lexically_normal())
        fail("publish", "symlinked snapshot path");
    if (fs::exists(dest)) {
        if (!fs::is_directory(dest) || source_digest(dest) != expected)
            fail("integrity", "damaged immutable snapshot: " + expected);
        return;
    }
    fs::create_directories(dest.parent_path());
    auto temp = dest.parent_path() / (".tmp-" + nonce());
    if (!fs::create_directory(temp))
        fail("publish", "cannot reserve a staging directory");
    struct Guard {
        Path path;
        ~Guard() {
            std::error_code ec;
            if (!path.empty())
                fs::remove_all(path, ec);
        }
    } cleanup{temp};
    for (auto &file : fs::directory_iterator(from)) {
        auto name = u8(file.path().filename());
        if (!package_metadata(name))
            continue;
        if (fs::is_symlink(file.path()) || !file.is_regular_file())
            fail("publish", "unexpected metadata: " + name);
        fs::copy_file(file.path(), temp / file.path().filename());
    }
    fs::copy(from / "src", temp / "src",
             fs::copy_options::recursive | fs::copy_options::skip_symlinks);
    if (source_digest(temp) != expected || source_digest(from) != expected)
        fail("stale", "source changed before publication");
    fs::rename(temp, dest);
    cleanup.path.clear();
}

int update_index(const Options &opt, Json *publication) {
    if (opt.arg == "bind" || opt.arg == "yank")
        return edit_index(opt);
    if (opt.arg == "check") {
        auto doc = native_index(path(opt.index_dir));
        size_t count = 0;
        for (const auto &pkg : doc.at("packages"))
            count += pkg.at("versions").size();
        if (opt.json)
            std::cout << Json{{"schema", 1},
                         {"format", "cx-index-check/1"},
                         {"status", "passed"},
                         {"packages", doc.at("packages").size()},
                         {"releases", count},
                         {"bindings", doc.value("bindings", Json::object()).size()},
                         {"indexId", hash(doc.dump())}}
                        .dump(2)
                 << "\n";
        else
            std::cout << "cx-index/1 OK  " << doc.at("packages").size() << " packages, " << count
                 << " releases\n";
        return 0;
    }
    if (opt.index_dir.empty() || opt.owner.empty() || opt.project_id.empty())
        fail("index", "cx index add needs --index-dir DIR --owner NAME --project CHECKOUT");
    identifier(opt.owner);
    identifier(opt.project_id);
    Project project(fs::current_path());
    Strings members = project.meta.at("publish").get<Strings>();
    if (!opt.selector.empty())
        members = {opt.selector};
    else if (!project.multi)
        members = {project.current};
    if (members.empty())
        fail("index", "set publish in cx.toml or select a library with -p");
    auto directory = fs::absolute(path(opt.index_dir));
    fs::create_directories(directory);
    auto file = local(directory, "index.json", "index");
    if (fs::is_symlink(directory / "index.json"))
        fail("index", "index.json must not be a symlink");
    Lock lock(directory / ".cx-index.lock");
    Json index = fs::exists(file) ? native_index(directory)
                                  : Json{{"format", "cx-index/1"}, {"packages", Json::object()}};
    auto original = index;
    std::set<string> added;
    std::map<Path, Json> snapshots;
    for (const auto &alias : members) {
        Options selection;
        selection.selector = alias;
        // The authored local index route has no online materialization flag.
        // Publication and packing were already local-only.
        selection.offline = opt.command=="index" || publication || opt.command=="pack" || opt.offline;
        auto plan = plans(project, selection).at(0);
        if (!plan.issues.empty())
            fail("index", join(plan.issues, "\n"));
        for (const auto &id : plan.order) {
            const auto &n = plan.nodes.at(id);
            if (!n.registry.is_null())
                continue;
            if (n.is_host || !n.tools.empty() || !n.cfg.contains("exports") ||
                fs::is_regular_file(n.dir / "src/main.cpp") ||
                fs::is_regular_file(n.dir / "src/main.cpp2"))
                fail("index", id + " must be a library with exported modules and no build tools");
            string name = n.cfg.at("name"), version = n.cfg.at("version");
            Json deps = Json::object();
            for (const auto &key : n.deps) {
                const auto &dep = plan.nodes.at(key);
                auto alias = dependency_alias(n, dep);
                if (dep.registry.contains("upstream"))
                    deps[alias] = vendor_record(plan, dep, snapshots);
                else
                    deps[alias] = {{"name", dep.cfg.at("name")},
                                   {"version", dep.cfg.at("version")}};
            }
            Json source = {{"project", opt.project_id},
                           {"path", u8(n.dir.lexically_relative(project.root))},
                           {"sha256", source_digest(n.dir)}};
            if (publication) {
                auto &checked = publication->at("sources");
                if (!checked.contains(id) || checked.at(id) != source.at("sha256"))
                    fail("stale", "source differs from the validated package: " + id);
                source["path"] = "sha256/" + source.at("sha256").get<string>();
                snapshots[n.dir] = source;
            }
            Json release = {{"version", version},     {"source", source},
                            {"dependencies", deps},   {"exports", n.cfg.at("exports")},
                            {"cpp", n.cfg.at("cpp")}, {"metadataTarget", plan.target.id}};
            auto &packages = index["packages"];
            if (!packages.contains(name))
                packages[name] = {{"owner", opt.owner}, {"versions", Json::array()}};
            auto &pkg = packages.at(name);
            if (pkg.at("owner") != opt.owner)
                fail("owner", name + " belongs to " + pkg.at("owner").get<string>());
            auto &versions = pkg.at("versions");
            bool present = false;
            for (const auto &old : versions) {
                if (old.at("version") != version)
                    continue;
                present = true;
                if (old != release)
                    fail(
                        "immutable",
                        name + "@" + version +
                            " already exists with different metadata or source. Bump the version.");
            }
            if (!present) {
                versions.push_back(release);
                std::sort(versions.begin(), versions.end(), [](const Json &a, const Json &b) {
                    return version_number(a.at("version")) < version_number(b.at("version"));
                });
                added.insert(name + "@" + version);
            }
        }
    }
    validate(index);
    if (publication) {
        (*publication)["added"] = added;
        (*publication)["indexChanged"] = original != index;
        (*publication)["indexSha256"] =
            hash(original == index && fs::exists(file) ? read(file) : index.dump(2) + "\n");
    }
    // Publish a self-contained source closure before switching the visible index.
    if (!opt.dry) {
        auto base = fs::canonical(directory);
        if (opt.command == "pack")
            base = base.parent_path();
        for (auto &[from, source] : snapshots)
            install_snapshot(base, from, source);
    }
    if (original != index && !opt.dry)
        write(file, index.dump(2) + "\n");
    if (publication)
        return 0;
    if (opt.json && opt.command == "index") {
        std::cout << Json{{"schema", 1},
                     {"format", "cx-index-edit/1"},
                     {"path", u8(file)},
                     {"added", added},
                     {"changed", original != index},
                     {"dryRun", opt.dry},
                     {"indexId", hash(index.dump())}}
                    .dump(2)
             << "\n";
        return 0;
    }
    auto &stream = opt.command == "pack" ? std::cerr : std::cout;
    for (const auto &name : added)
        stream << "Indexed  " << name << "\n";
    stream << "Local index  " << u8(file) << "  (" << added.size() << " new)\n";
    return 0;
}
} // namespace
int maintain_index(const Options &opt) { return update_index(opt, nullptr); }
int publish_index(const Options &opt, Json &report) { return update_index(opt, &report); }
} // namespace cx
