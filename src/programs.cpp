#include "programs.hpp"
#include <iostream>
#include "output.hpp"
#include <algorithm>
#include "manifest_schema_detail.hpp"

namespace cx {
namespace {
bool runnable(const Path &source) {
    static const std::set<Path> suffixes{".cpp", ".cc", ".cxx", ".cu", ".cpp2"};
    return suffixes.contains(source.extension());
}
Path checked_file(const Path &root, const string &relative) {
    auto real = local(root, relative, "program entry");
    auto file = root;
    for (auto &part : path(relative)) {
        file /= part;
        if (part == ".cx" || part == ".git" || fs::is_symlink(file))
            fail("path", "unsafe program entry " + relative);
    }
    if (!fs::is_regular_file(real) || !runnable(real))
        fail("entry", "expected a .cpp, .cc, .cxx, .cu or .cpp2 program at " + relative);
    return file;
}
} // namespace

Json Program::data(const Path &root) const {
    return {{"kind", example ? "example" : "program"},
            {"name", name},
            {"path", u8(file.lexically_relative(root))}};
}
string Program::product(const string &package) const {
    if (implicit || file.empty())
        return package;
    return package + (example ? ".example-" : ".bin-") + name;
}
Programs::Programs(const Path &root, const Json &cfg, bool include_examples) {
    auto add = [&](string name, const string &source, bool example, bool implicit) {
        static const string valid("^[a-zA-Z0-9_][a-zA-Z0-9_.-]{0,79}$");
        if (!manifest_detail::matches_pattern(valid, name) || name.back() == '.')
            fail("entry", "unsupported program name " + name + " from " + source);
        auto &group = example ? examples : binaries;
        if (group.contains(name))
            fail("entry", "duplicate " + name + " at " +
                              u8(group.at(name).file.lexically_relative(root)) + " and " + source);
        auto file = checked_file(root, source);
        if (!example && !files.insert(file).second)
            fail("entry", source + " is already a program entry");
        group.emplace(name, Program{name, file, example, implicit});
    };
    for (const char *file :
         {"src/main.cpp", "src/main.cpp2", "src/main.cu", "src/main.cc", "src/main.cxx"})
        if (fs::is_regular_file(root / file))
            add("main", file, false, true);
    if (cfg.contains("programs"))
        for (const auto &[name, entry] : cfg.at("programs").items())
            add(name, entry.get<string>(), false, false);
    auto scan = [&](const Path &dir, bool example) {
        if (fs::is_symlink(dir))
            fail("path", "symlink in program directory: " + u8(dir));
        if (!fs::is_directory(dir))
            return;
        std::vector<Path> candidates;
        for (const auto &entry : fs::directory_iterator(dir))
            if (runnable(entry.path()) && !files.contains(entry.path()) && entry.is_regular_file())
                candidates.push_back(entry.path());
        std::sort(candidates.begin(), candidates.end());
        for (const auto &file : candidates)
            add(u8(file.stem()), u8(file.lexically_relative(root)), example, false);
    };
    scan(root / "apps", false);
    if (include_examples)
        scan(root / "examples", true);
    preferred = cfg.value("default-run", "");
    if (!preferred.empty() && !binaries.contains(preferred))
        fail("entry", "package.default-run selects an unknown program: " + preferred);
    if (preferred.empty() && binaries.size() == 1)
        preferred = binaries.begin()->first;
}

Program Programs::select(const string &name, bool example) const {
    const auto &group = example ? examples : binaries;
    auto selected = name.empty() ? preferred : name;
    if (group.contains(selected))
        return group.at(selected);
    if (selected.empty() && group.empty())
        return {};
    Strings choices;
    for (const auto &[key, _] : group)
        choices.push_back(key);
    string option = example ? "--example" : "--bin";
    string message = selected.empty() ? "multiple programs without a default"
                                      : "unknown " + option + " " + selected;
    if (choices.empty())
        message += ". No matching entries. See cx run --list";
    else
        message += ". Choose " + option + " from: " + join(choices, ", ");
    internal::Failure error("entry", message);
    error.evidence = {{"option", option}, {"choices", choices}};
    throw error;
}

int list_programs(const Options &o) {
    Project project(fs::current_path());
    auto alias = o.selector.empty() ? project.current : o.selector;
    auto target = o.target.empty() ? host() : machine(o.target);
    auto cfg = project.package(alias, target, o.cpp, o.experiment, o.features);
    if (cfg.contains("native"))
        fail("entry", "a native source set declares its entry in [native]");
    auto dir = project.dirs.at(alias);
    Programs programs(dir, cfg, true);
    Json entries = Json::array();
    for (auto *group : {&programs.binaries, &programs.examples}) {
        for (const auto &[key, p] : *group) {
            auto row = p.data(dir);
            bool selected = !p.example && key == programs.preferred;
            row["default"] = selected;
            entries.push_back(row);
            if (!o.json)
                std::cout << (selected ? "* " : "  ") << (p.example ? "--example " : "--bin ") << key
                     << "  " << row.at("path").get<string>() << '\n';
        }
    }
    if (o.json)
        std::cout << json_text({{"format", "cx-programs/1"},
                           {"schema", 1},
                           {"package", alias},
                           {"target", target.id},
                           {"entries", entries}});
    else if (entries.empty())
        std::cout << "No entries in " << alias << ". Add a program to apps/ or examples/.\n";
    return 0;
}
} // namespace cx
