#pragma once
#include "package.hpp"

namespace cx {
// Every index format can be read over the same transports. Provenance is serializable
// and intentionally contains no absolute cache paths.
using GitDocuments = std::map<string, string>;
struct Registry {
    string name, format;
    Path directory;
    Json provenance = Json::object();
    std::shared_ptr<Temp> storage = {};
    std::shared_ptr<const GitDocuments> documents = {};
    Path catalog_cache = {};
    bool offline = false, dry = false;
};
struct Coordinate {
    string registry, name, version;
    string package() const { return registry + ":" + name; }
    string str() const { return package() + (version.empty() ? "" : "@" + version); }
};
Coordinate coordinate(const string &);
bool upstream_locator(const Json &);
const Strings &builtin_registries();
Json registry_specs(const Project &);
Registry open_registry(const Project *, const Options &, const string &, const string &pin = {});
Registry git_snapshot(const Path &root, const Options &, const string &, const Json &spec,
                      const string &pin = {});
string detect_registry(const Path &, const string &);
Registry git_package_source(const Registry &, const Path &root, const Options &,
                            const Json &release);
Json git_dependency(const Project &, Options &, string &alias);
Json git_release(const Path &dir, const string &name = "", const string &version = "");
void validate_index(const Json &);
int link_index(const Options &, const Path &root, const Json &release, const string &name,
               Json &report);
void verify_registry(const Registry &, const Path &root, const Options &, Json &report);
int registry_command(const Options &);
string registry_text(const Registry &, const string &relative);
Json upstream_package(const Registry &, const string &name, const string &version, bool installing,
                      const Machine &target = host(), const Json &settings = Json::object());
Json xmake_manifest(const Registry &, const string &name);
Json translate_recipe(const Registry &, const Json &row, const string &version, bool installing);
Json normalize_package(const Registry &, const Json &row);
void update_package_lock(const Plan &, const Options &);
void apply_diff(const Path &, const string &, int);
void extract_archive(const Path &, const Path &, bool git = false);
GitDocuments index_git_archive(const Path &, const string &);
void verify_integrity(const Path &, const string &);
void download(const Strings &urls, const Path &to, const string &integrity = {});
Path install_upstream(const Path &root, const Registry &, const Options &, Json &binding,
                      const Json &adapter);
struct UpstreamResolver {
    Project &project;
    const Options &opt;
    Plan &plan;
    const Json &frozen;
    std::map<string, Registry> registries;
    std::map<string, Json> mounted;
    std::map<string, Json> requirements;
    UpstreamResolver(Project &p, const Options &o, Plan &pl, const Json &f)
        : project(p), opt(o), plan(pl), frozen(f) {}
    string mount(const string &key, const Json &request, bool host, const Json &cfg);
};
bool imported_source(const Node &);
void upstream_flags(Strings &, const Plan &, const Node &, bool tests = false, const string& backend = "gnu");
} // namespace cx
