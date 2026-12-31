#include "project_selection.hpp"
#include <iostream>
#include "manifest.hpp"
#include "project_model_work.hpp"
#include "config_patterns.hpp"
#include "programs.hpp"
#include <algorithm>

namespace cx {
namespace {
using Fields = std::map<string, Json>;

// Use the TOML parser for quoted and dotted keys, including keys containing a literal dot.
Strings parts(const string &field) {
    if (field.size() > 4096 || field.find_first_of("\n\r") != string::npos)
        fail("config", "provide one TOML field, for example package.cpp");
    auto path = parse_toml(field + " = true", "--explain");
    Strings result;
    auto *value = &path;
    while (value->is_object() && value->size() == 1) {
        result.push_back(value->begin().key());
        value = &value->begin().value();
    }
    if (result.empty() || *value != true)
        fail("config", "expected a dotted TOML key");
    if (manifest_schema().at("$defs").at("package").at("properties").contains(result.front()))
        result.insert(result.begin(), "package");
    return result;
}
string dotted(Strings fields) {
    for (auto &field : fields)
        field = toml_key(field);
    return join(fields, ".");
}
Fields definitions(const Path &dir, const Path &root) {
    Fields result;
    for (auto &file : manifest_files(dir)) {
        auto entries = toml_locations(file, root);
        for (auto &[key, item] : entries.items())
            result.emplace(key, item);
    }
    return result;
}
Json explain(const Project &project, const Options &opt, const Machine &target, const string &alias,
             Json cfg) {
    auto selected = parts(opt.query);
    auto field = dotted(selected);
    auto platform = cfg.at("platform");
    cfg.erase("platform");
    auto effective = manifest_document(cfg);
    effective["platform"] = platform;
    const Json *resolved = &effective;
    for (auto &key : selected) {
        if (!resolved->is_object() || !resolved->contains(key))
            fail("config", "no active field " + field);
        resolved = &resolved->at(key);
    }
    if (resolved->is_object() && !resolved->empty())
        fail("config", "choose a field inside " + field);
    Json sources = Json::array();
    const auto package = definitions(project.dirs.at(alias), project.root);
    const auto workspace = project.multi ? definitions(project.root, project.root) : Fields{};
    auto include = [&](const Fields &locations, const string &name, const string &kind) {
        if (auto it = locations.find(name); it != locations.end()) {
            auto item = it->second;
            item["kind"] = kind;
            item["matchesValue"] = item.at("value") == *resolved;
            sources.push_back(std::move(item));
        }
    };
    auto flag = [&](const string &option, const Json &value) {
        sources.push_back({{"kind", "command-line"},
                           {"option", option},
                           {"value", value},
                           {"matchesValue", value == *resolved}});
    };
    auto member = field == "package.cpp" ? "cpp" : field;
    include(package, field, "package");
    for (auto &id : {target.os, target.id})
        include(package, "target." + toml_key(id) + "." + member, "target");
    if (!opt.experiment.empty())
        include(workspace, "experiments." + toml_key(opt.experiment) + "." + member, "experiment");
    if (selected.size() == 2 && selected.front() == "features")
        for (auto &setting : opt.features) {
            auto key = setting.substr(0, setting.find('='));
            if (key == selected.back())
                flag("--feature " + setting, !std::string_view(setting.data(), setting.size()).ends_with("=false"));
        }
    if (cfg.contains("features"))
        for (auto &[feature, on] : cfg.at("features").items())
            if (on == true)
                include(package, "feature." + toml_key(feature) + "." + member, "feature");
    include(workspace, "policy." + member, "policy");
    include(workspace, "policy.target." + toml_key(target.id) + "." + member, "target policy");
    Json rules = Json::array();
    if (field == "package.cpp") {
        if (opt.cpp)
            flag("--cpp", opt.cpp);
        include(workspace, "policy.default-cpp", "default");
        include(workspace, "policy.allowed-cpp", "constraint");
        if (cfg.at("toolchain").value("channel", "") == "preview")
            rules.push_back("preview requires C++26 or later");
        for (auto key : {"contracts", "reflection"})
            if (cfg.at("requires").value(key, false))
                rules.push_back("requires." + string(key) + " requires C++26 or later");
    } else if (field == "requires.reflection" && cfg.at("requires").value("annotations", false))
        rules.push_back("annotations require reflection");
    else if (field == "requires.annotations" &&
             cfg.at("requires").value("importedAnnotations", false))
        rules.push_back("imported annotations require annotations");
    if (sources.empty() && rules.empty())
        rules.push_back(selected.front() == "platform" ? "selected platform" : "CX default");
    return {{"format", "cx-config-origin/1"},
            {"package", alias},
            {"target", target.id},
            {"field", field},
            {"value", *resolved},
            {"definitions", sources},
            {"rules", rules}};
}
int show_config(Project &project, const Options &opt) {
    if (opt.workspace && !opt.selector.empty())
        fail("config", "select one member or the workspace");
    auto selected = opt.selector.empty() ? project.current : opt.selector;
    auto target = opt.target.empty() ? host() : machine(opt.target);
    if (!project.dirs.contains(selected))
        fail("config", "unknown package " + selected);
    if (opt.preview) {
        if (!opt.features.empty() || !opt.target.empty() || !opt.experiment.empty() || opt.cpp)
            fail("config",
                 "--toml prints authored settings before applying target or feature choices");
        const auto &dir = opt.workspace ? project.root : project.dirs.at(selected);
        auto doc = read_manifest(dir);
        check_manifest(doc, dir / "cx.toml", opt.workspace && project.multi);
        std::cout << emit_toml(doc);
        return 0;
    }
    Json settings = Json::object();
    for (auto &[alias, dir] : project.dirs) {
        if (!opt.workspace && selected != alias)
            continue;
        settings[alias] = project.package(alias, target, opt.cpp, opt.experiment, opt.features);
        if (opt.format_check && !settings[alias].contains("native"))
            static_cast<void>(Programs(dir, settings[alias], false));
    }
    if (opt.format_check) {
        Json items = Json::array();
        for (auto &[id, cfg] : settings.items())
            items.push_back({{"alias", id},
                             {"name", cfg.at("name")},
                             {"cpp", cfg.at("cpp")},
                             {"configSha256", hash(cfg.dump())}});
        if (opt.json)
            std::cout << Json{{"format", "cx-config-check/1"},
                         {"target", target.id},
                         {"packages", items},
                         {"status", "valid"},
                         {"work",project_model_work->report()}}
                        .dump(2)
                 << "\n";
        else
            std::cout << "Valid  " << items.size() << " package(s) on " << target.id << "\n";
    } else if (!opt.query.empty()) {
        auto info = explain(project, opt, target, selected, settings.at(selected));
        if (opt.json) {
            std::cout << info.dump(2) << "\n";
            return 0;
        }
        std::cout << info.at("field").get<string>() << " = " << info.at("value").dump() << "  (" << selected
             << ", " << target.id << ")\n";
        for (auto &row : info.at("definitions")) {
            std::cout << "  " << row.at("kind").get<string>() << "  ";
            if (row.contains("file"))
                std::cout << row.at("file").get<string>() << ":" << row.at("line").dump() << ":"
                     << row.at("column").dump() << "  " << row.at("field").get<string>() << " = "
                     << row.at("value").dump();
            else
                std::cout << row.at("option").get<string>() << "  " << row.at("value").dump();
            std::cout << "\n";
        }
        for (auto &rule : info.at("rules"))
            std::cout << "  " << rule.get<string>() << "\n";
    } else
        std::cout << (opt.workspace ? settings : settings.at(selected)).dump(2) << "\n";
    return 0;
}
} // namespace

int config_command(const Options &opt) { return config_command(opt, {}); }
int config_command(const Options &opt, const Path &manifest_directory) {
    ProjectModelScope model(true);
    try {
        Project project(manifest_directory.empty() ? fs::current_path() : manifest_directory);
        return show_config(project, opt);
    } catch (const internal::Failure &error) {
        if (!opt.json || !opt.format_check)
            throw;
        Json item = {{"code", error.code}, {"message", error.what()}};
        if (auto located = dynamic_cast<const ManifestProblem *>(&error))
            item = located->diagnostic;
        Json diagnostics=Json::array({item});
        if(auto pattern=dynamic_cast<const ConfigPatternError*>(&error)) diagnostics=pattern->diagnostics;
        std::cout << Json{{"format", "cx-config-check/1"},
                     {"status", "invalid"},
                     {"diagnostics", diagnostics},{"work",model.work().report()}}
                    .dump(2)
             << "\n";
        return 1;
    }
}
} // namespace cx
