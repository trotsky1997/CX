// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
namespace cx::migration::cmake {
namespace {
bool visibility(const string &s) { return s == "PUBLIC" || s == "PRIVATE" || s == "INTERFACE"; }
void header_properties(Model &target) {
    Strings own, exposed, module_own, module_exposed;
    for (const auto &name : target.header_set_order) {
        const auto &set = target.header_sets.at(name);
        const bool headers = set.type == "HEADERS";
        if (set.visibility != "INTERFACE")
            (headers ? own : module_own).push_back(name);
        if (set.visibility != "PRIVATE")
            (headers ? exposed : module_exposed).push_back(name);
        Strings dirs, files;
        for (const auto &piece : set.directories)
            dirs.push_back(piece.value);
        for (const auto &piece : set.files)
            files.push_back(piece.value);
        const string prefix = headers ? "HEADER" : "CXX_MODULE";
        target.settings[prefix + "_DIRS_" + name] = join(dirs, ";");
        target.settings[prefix + "_SET_" + name] = join(files, ";");
        if (name == set.type) {
            target.settings[prefix + "_DIRS"] = join(dirs, ";");
            target.settings[prefix + "_SET"] = join(files, ";");
        }
    }
    target.settings["HEADER_SETS"] = join(own, ";");
    target.settings["INTERFACE_HEADER_SETS"] = join(exposed, ";");
    target.settings["CXX_MODULE_SETS"] = join(module_own, ";");
    target.settings["INTERFACE_CXX_MODULE_SETS"] = join(module_exposed, ";");
}
size_t header_set(Model &target, const Strings &args, size_t start, const string &mode,
                  const Location &at, const Path &dir) {
    expect(args, start + 2, at, "FILE_SET");
    const auto &name = args[start + 1];
    const bool builtin = name == "HEADERS" || name == "CXX_MODULES" || name == "SOURCES" ||
                         name == "SYCL" || name == "SYCL_HEADERS";
    const auto letter = [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); };
    if (name.empty() || !std::all_of(name.begin(), name.end(), [&](char c) {
            return letter(c) || (c >= '0' && c <= '9') || c == '_';
        }) || (!builtin && (name.front() == '_' || (name.front() >= 'A' && name.front() <= 'Z'))))
        at.error("invalid or reserved file set name " + name, "file-set");
    if (mode.empty() || (target.kind == "interface" && mode != "INTERFACE") ||
        target.kind == "import")
        at.error("header file sets need valid target visibility; interface libraries require "
                 "INTERFACE and imported targets need a separate adapter", "file-set");
    if (builtin && name != "HEADERS" && name != "CXX_MODULES")
        at.error("only HEADERS and CXX_MODULES file sets are supported, not " + name, "file-set");
    const bool created = !target.header_sets.contains(name);
    string type = !created ? target.header_sets.at(name).type : builtin ? name : "";
    string field;
    bool seen_type = false, seen_dirs = false;
    Strings directories, files;
    size_t i = start + 2;
    for (; i < args.size() && args[i] != "FILE_SET" && !visibility(args[i]); ++i) {
        const auto &value = args[i];
        if (value == "TYPE") {
            if (seen_type)
                at.error("repeated file set TYPE", "file-set");
            expect(args, i + 2, at, "FILE_SET TYPE");
            type = args[++i];
            seen_type = true;
            field.clear();
        } else if (value == "BASE_DIRS") {
            field = value;
            seen_dirs = true;
        } else if (value == "FILES")
            field = value;
        else if (field == "BASE_DIRS")
            directories.push_back(value);
        else if (field == "FILES")
            files.push_back(value);
        else
            at.error("expected TYPE, BASE_DIRS or FILES in header file set", "file-set");
    }
    if (type != "HEADERS" && type != "CXX_MODULES")
        at.error(type.empty() ? "a named file set needs TYPE on its first declaration"
                              : "only HEADERS and CXX_MODULES file sets are supported, not " + type, "file-set");
    if (builtin && type != name)
        at.error("a built-in file set name must retain its matching TYPE", "file-set");
    if (type == "CXX_MODULES" && (mode == "INTERFACE" ||
                                   (target.kind != "static" && target.kind != "app")))
        at.error("CXX_MODULES require PRIVATE or PUBLIC scope on a static library or executable; "
                 "INTERFACE, imported and other target kinds need an adapter", "file-set");
    if (seen_dirs && directories.empty())
        at.error("BASE_DIRS requires a directory", "file-set");
    if (created) {
        if (target.header_sets.size() >= 128)
            at.error("header file set count limit", "limit");
        target.header_sets[name] = {name, type, mode, at, {}, {}, {}, {}};
        target.header_set_order.push_back(name);
        if (directories.empty())
            directories.push_back(u8(dir));
    }
    auto &set = target.header_sets.at(name);
    if (set.type != type)
        at.error("a file set cannot change TYPE across declarations", "file-set");
    if (set.visibility != mode)
        at.error("changing header file set visibility across declarations needs an adapter", "file-set");
    Strings include_dirs;
    for (auto value : directories) {
        if (value.find("$<") == string::npos)
            value = u8((dir / path(value)).lexically_normal());
        set.directories.push_back({value, at, dir});
        if (type == "HEADERS")
            include_dirs.push_back("$<BUILD_INTERFACE:" + value + ">");
    }
    if (mode != "INTERFACE")
        target.own.add("INCLUDE_DIRECTORIES", include_dirs, at, dir);
    if (mode != "PRIVATE")
        target.exposed.add("INCLUDE_DIRECTORIES", include_dirs, at, dir);
    for (auto value : files) {
        const auto &base = value.starts_with("$<") ? target.dir : dir;
        if (value.find("$<") == string::npos)
            value = u8((base / path(value)).lexically_normal());
        set.files.push_back({value, at, base});
    }
    header_properties(target);
    return i;
}
void test_properties(Project &p, const string &name, const Strings &a, const Location &at) {
    if (!p.tests.contains(name))
        at.error("unknown test " + name, "test");
    auto &test = p.tests.at(name).test;
    for (size_t i = 0; i < a.size(); i += 2) {
        expect(a, i + 2, at, "test properties");
        auto &key = a[i], &val = a[i + 1];
        if (key == "TIMEOUT")
            test.timeout = number(val, at, 1, 86400);
        else if (key == "LABELS")
            test.labels = list(val);
        else if ((key == "WILL_FAIL" || key == "DISABLED") && !truth(val))
            continue;
        else
            at.error("unsupported test property " + key, "test");
    }
}
void assign(Model &t, string key, const string &val, const Location &at, const Path &dir,
            bool append) {
    bool expose = key.starts_with("INTERFACE_");
    auto k = expose ? key.substr(10) : key;
    static const std::set<string> arrays = {"COMPILE_OPTIONS",     "COMPILE_DEFINITIONS",
                                            "INCLUDE_DIRECTORIES", "SYSTEM_INCLUDE_DIRECTORIES",
                                            "COMPILE_FEATURES",    "LINK_LIBRARIES",
                                            "LINK_OPTIONS",        "SOURCES"};
    if (arrays.contains(k)) {
        auto &props = expose ? t.exposed : t.own;
        if (!append)
            props.values.erase(k);
        props.add(k, list(val), at, dir);
        return;
    }
    static const std::set<string> values = {"OUTPUT_NAME",
                                            "ARCHIVE_OUTPUT_NAME",
                                            "CXX_STANDARD",
                                            "CXX_EXTENSIONS",
                                            "CXX_STANDARD_REQUIRED",
                                            "C_STANDARD",
                                            "C_EXTENSIONS",
                                            "C_STANDARD_REQUIRED",
                                            "LINKER_LANGUAGE",
                                            "PREFIX",
                                            "SUFFIX",
                                            "POSITION_INDEPENDENT_CODE",
                                            "CXX_VISIBILITY_PRESET",
                                            "C_VISIBILITY_PRESET",
                                            "VISIBILITY_INLINES_HIDDEN",
                                            "DEFINE_SYMBOL",
                                            "VERSION",
                                            "SOVERSION",
                                            "PUBLIC_HEADER",
                                            "PRIVATE_HEADER",
                                            "FOLDER",
                                            "EXCLUDE_FROM_ALL",
                                            "EXPORT_NAME",
                                            "CXX_SCAN_FOR_MODULES",
                                            "SYSTEM",
                                            "WINDOWS_EXPORT_ALL_SYMBOLS",
                                            "INTERPROCEDURAL_OPTIMIZATION"};
    if (!values.contains(k) && !k.starts_with("COMPILE_PDB_") && !k.ends_with("_POSTFIX") &&
        !k.starts_with("OUTPUT_NAME_") && !k.starts_with("ARCHIVE_OUTPUT_NAME_") &&
        !k.ends_with("_OUTPUT_DIRECTORY") && !k.starts_with("VS_"))
        at.error("unsupported target property " + key, "property");
    if (append)
        at.error("cannot append a scalar target property", "property");
    if (k == "EXCLUDE_FROM_ALL")
        t.exclude = truth(val);
    if (k == "LINKER_LANGUAGE" && val != "C" && val != "CXX")
        at.error("unsupported linker language " + val, "language");
    t.settings[key] = val;
}
void target_arguments(Model &t, const string &cmd, const Strings &a, const Location &at,
                      const Path &dir) {
    static const Variables kinds = {{"target_compile_definitions", "COMPILE_DEFINITIONS"},
                                    {"target_compile_features", "COMPILE_FEATURES"},
                                    {"target_include_directories", "INCLUDE_DIRECTORIES"},
                                    {"target_compile_options", "COMPILE_OPTIONS"},
                                    {"target_link_options", "LINK_OPTIONS"},
                                    {"target_sources", "SOURCES"},
                                    {"target_link_libraries", "LINK_LIBRARIES"}};
    string key = kinds.at(cmd), mode;
    bool before = false, system = false, private_link = false;
    bool links = cmd == "target_link_libraries";
    if (links && a.size() > 1 && !visibility(a[1]))
        mode = "PUBLIC";
    size_t i = 1;
    while (i < a.size() && (a[i] == "SYSTEM" || a[i] == "BEFORE" || a[i] == "AFTER")) {
        if (a[i] == "SYSTEM")
            system = true;
        else
            before = a[i] == "BEFORE";
        ++i;
    }
    if (system)
        key = "SYSTEM_INCLUDE_DIRECTORIES";
    Strings values;
    auto flush = [&] {
        if (values.empty())
            return;
        if (mode.empty())
            at.error("missing target visibility for " + cmd, "syntax");
        if (t.kind == "interface" && mode != "INTERFACE")
            at.error("an interface library requires INTERFACE usage requirements", "target");
        if (mode != "INTERFACE")
            t.own.add(key, values, at, dir, before);
        if (mode != "PRIVATE")
            t.exposed.add(key, values, at, dir, before);
        else if (links && (t.kind == "static" || t.kind == "objects")) {
            // Keep private link operands in the declared interface position.
            // They resolve symbols at the final link without exporting headers,
            // macros or other compile settings to downstream targets.
            Strings private_links;
            for (const auto &item : values)
                private_links.push_back("$<LINK_ONLY:" + item + ">");
            t.exposed.add(key, private_links, at, dir, before);
        }
        values.clear();
    };
    string qualifier;
    for (; i < a.size(); ++i) {
        auto value = a[i];
        if (visibility(value)) {
            flush();
            mode = value;
            continue;
        }
        if (links && (value == "debug" || value == "optimized" || value == "general")) {
            if (!qualifier.empty())
                at.error("duplicate link qualifier", "syntax");
            qualifier = value;
            continue;
        }
        if (links && !qualifier.empty()) {
            if (qualifier == "debug")
                value = "$<$<CONFIG:Debug>:" + value + ">";
            else if (qualifier == "optimized")
                value = "$<$<NOT:$<CONFIG:Debug>>:" + value + ">";
            qualifier.clear();
        }
        if (key == "SOURCES" && value == "FILE_SET") {
            flush();
            i = header_set(t, a, i, mode, at, dir) - 1;
            continue;
        }
        if (links && mode == "PRIVATE")
            private_link = true;
        values.push_back(value);
    }
    if (!qualifier.empty())
        at.error("link qualifier without a library", "syntax");
    if (private_link && t.kind == "interface")
        at.error("an interface cannot consume private link dependencies", "target");
    flush();
}
} // namespace
bool Project::targets(Scope &sc, const string &cmd, const Strings &a, const Location &at) {
    auto require = [&](size_t n) { expect(a, n, at, cmd); };
    auto find = [&](const string &name) -> Model & {
        if (!models.contains(name))
            at.error("missing or aliased target " + name, "target");
        return models.at(name);
    };
    auto props = [&](string key = "PROPERTIES") {
        auto it = std::find(a.begin(), a.end(), key);
        if (it == a.end())
            at.error(cmd + " is missing " + key, "syntax");
        return static_cast<size_t>(it - a.begin());
    };
    if (cmd == "add_dependencies") {
        require(2);
        if (models.contains(a.front())) {
            for (const auto &dependency : slice(a, 1))
                unique_add(models.at(a.front()).order_targets, dependency);
        } else if (custom.contains(a.front()) && !custom.at(a.front()).target.empty()) {
            for (const auto &dependency : slice(a, 1))
                custom.at(a.front()).depends.push_back({dependency, at, sc.dir});
        } else at.error("add_dependencies requires a declared target", "target");
        return true;
    }
    if (cmd == "add_library" || cmd == "add_executable") {
        require(1);
        string id = a[0];
        if (id.empty() || id.find_first_of("/\\;\r\n") != string::npos || models.contains(id) || custom.contains(id) ||
            aliases.contains(id))
            at.error("invalid or duplicate target " + id, "target");
        if (a.size() > 1 && a[1] == "ALIAS") {
            require(3);
            auto base = resolve(a[2], at);
            find(base);
            if (a.size() != 3)
                at.error("invalid target alias", "syntax");
            aliases[id] = base;
            return true;
        }
        Model t;
        t.name = id;
        t.kind = cmd == "add_executable"                ? "app"
                 : truth(sc.value("BUILD_SHARED_LIBS")) ? "shared"
                                                        : "static";
        t.at = at;
        t.dir = sc.dir;
        t.binary = sc.binary;
        t.exclude = sc.exclude;
        t.own = sc.defaults;
        for (auto &[key, v] : sc.vars)
            if (key.starts_with("CMAKE_") && !key.starts_with("CMAKE_VERSION"))
                t.settings[key.substr(6)] = v;
        size_t i = 1;
        while (i < a.size()) {
            auto &val = a[i];
            if (val == "IMPORTED" || val == "MODULE" || val == "UNKNOWN" || val == "WIN32" ||
                val == "MACOSX_BUNDLE")
                at.error("unsupported " + cmd + " mode " + val, "target");
            if (val == "EXCLUDE_FROM_ALL")
                t.exclude = true;
            else if (cmd == "add_library" &&
                     (val == "STATIC" || val == "SHARED" || val == "OBJECT" || val == "INTERFACE"))
                t.kind = val == "OBJECT" ? "objects" : lower(val);
            else
                break;
            ++i;
        }
        t.own.add("SOURCES", slice(a, i), at, sc.dir);
        models.emplace(id, std::move(t));
        return true;
    }
    if (cmd == "target_sources" || cmd == "target_include_directories" ||
        cmd == "target_compile_definitions" || cmd == "target_compile_options" ||
        cmd == "target_compile_features" || cmd == "target_link_libraries" ||
        cmd == "target_link_options") {
        require(1);
        target_arguments(find(a[0]), cmd, a, at, sc.dir);
        return true;
    }
    if (cmd == "add_definitions" || cmd == "add_compile_definitions" ||
        cmd == "include_directories" || cmd == "add_compile_options" || cmd == "add_link_options" ||
        cmd == "link_libraries") {
        bool before = false, system = false;
        size_t start = 0;
        if (cmd == "include_directories")
            while (start < a.size() &&
                   (a[start] == "BEFORE" || a[start] == "AFTER" || a[start] == "SYSTEM")) {
                if (a[start] == "SYSTEM")
                    system = true;
                else
                    before = a[start] == "BEFORE";
                ++start;
            }
        string key = cmd == "add_compile_definitions" ? "COMPILE_DEFINITIONS"
                     : cmd == "include_directories"
                         ? (system ? "SYSTEM_INCLUDE_DIRECTORIES" : "INCLUDE_DIRECTORIES")
                     : cmd == "add_link_options" ? "LINK_OPTIONS"
                     : cmd == "link_libraries"   ? "LINK_LIBRARIES"
                                                 : "COMPILE_OPTIONS";
        sc.defaults.add(key, slice(a, start), at, sc.dir, before);
        if (cmd == "include_directories" || cmd == "add_compile_definitions" ||
            cmd == "add_definitions")
            for (auto &[_, model] : models)
                if (model.dir == sc.dir)
                    model.own.add(key, slice(a, start), at, sc.dir, before);
        return true;
    }
    if (cmd == "get_target_property") {
        require(3);
        auto &t = find(resolve(a[1], at));
        auto key = a[2];
        string value = a[0] + "-NOTFOUND";
        if (key == "NAME")
            value = t.name;
        else if (key == "TYPE")
            value = t.kind == "app"       ? "EXECUTABLE"
                    : t.kind == "objects" ? "OBJECT_LIBRARY"
                                          : upper(t.kind) + "_LIBRARY";
        else if (t.settings.contains(key))
            value = t.settings.at(key);
        else {
            auto &pieces =
                key.starts_with("INTERFACE_") ? t.exposed.get(key.substr(10)) : t.own.get(key);
            Strings all;
            for (auto &piece : pieces)
                all.push_back(piece.value);
            if (!all.empty())
                value = join(all, ";");
        }
        sc.put(a[0], value);
        return true;
    }
    if (cmd == "set_target_properties" || cmd == "set_tests_properties" ||
        cmd == "set_source_files_properties") {
        auto i = props();
        auto fields = slice(a, i + 1);
        if (!i || fields.empty() || fields.size() % 2)
            at.error("expected names followed by property/value pairs", "syntax");
        for (auto &name : slice(a, 0, i)) {
            if (cmd == "set_tests_properties") {
                test_properties(*this, name, fields, at);
                continue;
            }
            for (size_t j = 0; j < fields.size(); j += 2) {
                auto &key = fields[j], &v = fields[j + 1];
                if (cmd == "set_target_properties")
                    assign(find(name), key, v, at, sc.dir, false);
                else {
                    static const std::set<string> allowed = {
                        "COMPILE_OPTIONS", "COMPILE_DEFINITIONS",
                        "COMPILE_FLAGS",   "INCLUDE_DIRECTORIES",
                        "LANGUAGE",        "HEADER_FILE_ONLY"};
                    if (!allowed.contains(key))
                        at.error("unsupported source property " + key, "property");
                    auto &bucket = perFile[ctx.file(sc.dir, name, at)];
                    bucket.values.erase(key);
                    bucket.add(key, list(v), at, sc.dir);
                }
            }
        }
        return true;
    }
    if (cmd == "set_property") {
        require(3);
        auto i = props("PROPERTY");
        expect(a, i + 2, at, cmd);
        auto key = a[i + 1], v = join(slice(a, i + 2), ";");
        auto names = slice(a, 1, i);
        bool append = !names.empty() && names.back() == "APPEND";
        if (append)
            names.pop_back();
        if (a[0] == "CACHE" && (key == "STRINGS" || key == "ADVANCED"))
            return true;
        if (a[0] == "GLOBAL" && (key == "USE_FOLDERS" || key == "PREDEFINED_TARGETS_FOLDER"))
            return true;
        for (auto &id : names) {
            if (a[0] == "TARGET")
                assign(find(id), key, v, at, sc.dir, append);
            else if (a[0] == "TEST" && !append)
                test_properties(*this, id, {key, v}, at);
            else if (a[0] == "SOURCE" &&
                     (key == "COMPILE_DEFINITIONS" || key == "COMPILE_OPTIONS" ||
                      key == "INCLUDE_DIRECTORIES")) {
                auto &bucket = perFile[ctx.file(sc.dir, id, at)];
                if (!append)
                    bucket.values.erase(key);
                bucket.add(key, list(v), at, sc.dir);
            } else
                at.error("unsupported " + a[0] + " property " + key, "property");
        }
        if (names.empty())
            at.error("unsupported implicit property scope", "property");
        return true;
    }
    if (cmd == "enable_testing") {
        testing = true;
        return true;
    }
    if (cmd == "add_test") {
        require(2);
        size_t pos = 0;
        bool named = a.front() == "NAME";
        if (named) {
            require(4);
            ++pos;
        }
        string label = a[pos++];
        if (named && a[pos++] != "COMMAND")
            at.error("add_test requires COMMAND following NAME", "test");
        auto exe = a[pos++];
        if (tests.contains(label) || label.empty() || label.contains('/') ||
            label.find_first_of("\n\r") != string::npos)
            at.error("invalid or duplicate test name", "test");
        Test test;
        test.label = label;
        test.origin = at;
        for (; pos < a.size(); ++pos) {
            if (named && (a[pos] == "CONFIGURATIONS" || a[pos] == "WORKING_DIRECTORY" ||
                          a[pos] == "COMMAND_EXPAND_LISTS"))
                at.error("test option requires a manual contract: " + a[pos], "test");
            if (credential(a[pos]) || a[pos].contains(u8(ctx.root)))
                at.error("nonportable test argument", "test");
            test.args.push_back(expr(a[pos], at, "TEST"));
        }
        tests.emplace(label, TestCase{exe, test});
        return true;
    }
    if (cmd == "install") {
        require(1);
        if (std::find(a.begin(), a.end(), "EXPORT") != a.end() ||
            std::find(a.begin(), a.end(), "FILE_SET") != a.end() ||
            std::find(a.begin(), a.end(), "CXX_MODULES_BMI") != a.end())
            module_install = at;
        if (a[0] == "CODE" || a[0] == "SCRIPT")
            at.error("install script requires manual review", "command");
        if (a[0] == "TARGETS") {
            auto to = std::find(a.begin(), a.end(), "DESTINATION");
            string dest = to != a.end() && to + 1 != a.end() ? *(to + 1) : "(default)";
            for (size_t i = 1; i < a.size() && models.contains(a[i]); ++i)
                unique_add(find(a[i]).install, dest);
        }
        ctx.note("Install rules are retained for review. Generated packages build targets and run "
                 "selected tests only.");
        return true;
    }
    return false;
}
} // namespace cx::migration::cmake
