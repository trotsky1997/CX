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
void test_properties(Project &p, const string &name, const Strings &a, const Location &at,
                     bool append = false, bool remove = false) {
    if (!p.tests.contains(name))
        at.error("unknown test " + name, "test");
    auto &entry = p.tests.at(name);
    auto &test = entry.test;
    for (size_t i = 0; i < a.size(); i += 2) {
        expect(a, i + 2, at, "test properties");
        auto &key = a[i], &val = a[i + 1];
        if (append && key != "LABELS")
            at.error("unsupported TEST property append " + key, "property");
        if (key == "TIMEOUT")
            test.timeout = remove ? 0 : number(val, at, 1, 86400);
        else if (key == "LABELS")
            apply_test_labels(test, val, append);
        else if (!((key == "WILL_FAIL" || key == "DISABLED") && (remove || !truth(val))))
            at.error("unsupported test property " + key, "test");
        if (append) {
            if (!val.empty()) {
                auto &raw = entry.raw_properties[key];
                if (!raw.empty()) raw += ';';
                raw += val;
            }
        } else if (remove)
            entry.raw_properties.erase(key);
        else
            entry.raw_properties[key] = val;
    }
}
void assign_source_scalar(Properties &bucket, const string &key, const string &value,
                          const Location &at, const Path &dir, bool append) {
    if (append)
        at.error("cannot append scalar source property " + key, "property");
    if (value.contains(';') ||
        (key == "LANGUAGE" && !value.empty() && value != "C" && value != "CXX"))
        at.error("unsupported scalar source property value " + key, "property");
    const auto &previous = bucket.get(key);
    if (!previous.empty() && previous.back().dir != dir)
        at.error("multiple directory scopes for source property " + key, "property");
    bucket.values.erase(key);
    bucket.add(key, {value}, at, dir);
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
                                            "INTERPROCEDURAL_OPTIMIZATION",
                                            "DISABLE_PRECOMPILE_HEADERS"};
    if (!values.contains(k) && !k.starts_with("COMPILE_PDB_") && !k.ends_with("_POSTFIX") &&
        !k.starts_with("OUTPUT_NAME_") && !k.starts_with("ARCHIVE_OUTPUT_NAME_") &&
        !k.ends_with("_OUTPUT_DIRECTORY") && !k.starts_with("VS_"))
        at.error("unsupported target property " + key, "property");
    if (append)
        at.error("cannot append a scalar target property", "property");
    if (k == "DISABLE_PRECOMPILE_HEADERS" && expose)
        at.error("DISABLE_PRECOMPILE_HEADERS is a target-local property", "property");
    if (k == "EXCLUDE_FROM_ALL")
        t.exclude = truth(val);
    if (k == "LINKER_LANGUAGE" && val != "C" && val != "CXX")
        at.error("unsupported linker language " + val, "language");
    t.settings[key] = val;
    if (k == "DISABLE_PRECOMPILE_HEADERS") {
        t.own.values.erase(k);
        t.own.add(k, {val}, at, dir);
    }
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
void apply_directory_includes(Scope &scope, std::map<string, Model> &models,
                              const Strings &args, const Location &at) {
    bool before = boolean(scope.value("CMAKE_INCLUDE_DIRECTORIES_BEFORE")), system = false;
    size_t start = 0;
    while (start < args.size() &&
           (args[start] == "BEFORE" || args[start] == "AFTER" || args[start] == "SYSTEM")) {
        if (args[start] == "SYSTEM") system = true;
        else before = args[start] == "BEFORE";
        ++start;
    }
    const string key = system ? "SYSTEM_INCLUDE_DIRECTORIES" : "INCLUDE_DIRECTORIES";
    const auto paths = slice(args, start);
    scope.defaults.add(key, paths, at, scope.dir, before);
    for (auto &[_, model] : models)
        if (model.dir == scope.dir)
            model.own.add(key, paths, at, scope.dir, before);
}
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
        directory_target_names[sc.dir].push_back(id);
        return true;
    }
    if (cmd == "target_precompile_headers") {
        require(3);
        auto &model = find(a.front());
        if (model.kind == "interface" || model.kind == "import" || a[1] != "PRIVATE")
            at.error("static precompiled headers support only PRIVATE on a local compiled target", "precompile");
        Strings headers;
        for (size_t i = 2; i < a.size(); ++i) {
            const auto &value = a[i];
            if (value == "PRIVATE") continue;
            if (visibility(value) || value == "REUSE_FROM" || value.empty() ||
                value.contains("$<") || value.contains('\0') ||
                value.find_first_of("\r\n\"\\") != string::npos)
                at.error("unsupported static PRIVATE precompiled header spelling", "precompile");
            if (value.starts_with("<")) {
                auto safe = [](char ch) {
                    return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') ||
                           (ch >= '0' && ch <= '9');
                };
                if (value.size() < 3 || !value.ends_with(">") || !safe(value[1]) ||
                    value.contains("..") ||
                    !std::all_of(value.begin() + 1, value.end() - 1, [&](char ch) {
                        return safe(ch) || ch == '_' || ch == '.' || ch == '/' || ch == '+' || ch == '-';
                    }))
                    at.error("invalid system precompiled header spelling", "precompile");
                headers.push_back(value);
            } else {
                if (value.find_first_of("<>;") != string::npos)
                    at.error("unsupported static PRIVATE precompiled header spelling", "precompile");
                headers.push_back(u8((sc.dir / path(value)).lexically_normal()));
            }
        }
        if (headers.empty()) at.error("PRIVATE precompiled header list is empty", "precompile");
        model.own.add("PRECOMPILE_HEADERS", headers, at, sc.dir);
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
    if (cmd == "include_directories") {
        apply_directory_includes(sc, models, a, at);
        return true;
    }
    if (cmd == "add_definitions" || cmd == "add_compile_definitions" ||
        cmd == "add_compile_options" || cmd == "add_link_options" || cmd == "link_libraries") {
        string key = cmd == "add_compile_definitions" ? "COMPILE_DEFINITIONS"
                     : cmd == "add_link_options" ? "LINK_OPTIONS"
                     : cmd == "link_libraries"   ? "LINK_LIBRARIES"
                                                 : "COMPILE_OPTIONS";
        sc.defaults.add(key, a, at, sc.dir);
        if (cmd == "add_compile_definitions" || cmd == "add_definitions")
            for (auto &[_, model] : models)
                if (model.dir == sc.dir)
                    model.own.add(key, a, at, sc.dir);
        return true;
    }
    if (cmd == "get_test_property" ||
        (cmd == "get_property" && a.size() >= 2 && a[1] == "TEST")) {
        const bool general = cmd == "get_property";
        if ((!general && (a.size() != 3 || a[0].empty() || a[2].empty())) ||
            (general && ((a.size() != 5 && a.size() != 6) || a[0].empty() || a[2].empty() ||
                         a[3] != "PROPERTY" || (a.size() == 6 && a[5] != "SET"))))
            at.error("expected current-directory test property value or SET query", "property");
        const auto &key = a[general ? 4 : 1];
        const auto &name = a[general ? 2 : 0];
        const auto &out = a[general ? 0 : 2];
        if (key != "LABELS" && key != "TIMEOUT" && key != "WILL_FAIL" && key != "DISABLED")
            at.error("unsupported test property query " + key, "property");
        const auto entry = tests.find(name);
        const bool present = entry != tests.end() && entry->second.directory == sc.dir;
        if (general && !present)
            at.error("unknown test in current directory " + name, "test");
        const bool set = present && entry->second.raw_properties.contains(key);
        if (general && a.size() == 6)
            sc.put(out, set ? "1" : "0");
        else if (set)
            sc.put(out, entry->second.raw_properties.at(key));
        else if (general)
            sc.vars.erase(out);
        else
            sc.put(out, "NOTFOUND");
        return true;
    }
    if (cmd == "get_target_property" ||
        (cmd == "get_property" && a.size() >= 2 && a[1] == "TARGET")) {
        const bool general = cmd == "get_property";
        if ((!general && (a.size() != 3 || a[0].empty())) ||
            (general && ((a.size() != 5 && a.size() != 6) || a[0].empty() ||
                         a[3] != "PROPERTY" || (a.size() == 6 && a[5] != "SET"))))
            at.error("expected a target property value or SET query", "property");
        auto &t = find(resolve(a[general ? 2 : 1], at));
        auto key = a[general ? 4 : 2];
        std::optional<string> value;
        if (key == "NAME")
            value = t.name;
        else if (key == "SOURCE_DIR")
            value = u8(t.dir);
        else if (key == "BINARY_DIR")
            value = u8(t.binary);
        else if (key == "TYPE")
            value = t.kind == "app"       ? "EXECUTABLE"
                    : t.kind == "objects" ? "OBJECT_LIBRARY"
                                          : upper(t.kind) + "_LIBRARY";
        else if (t.settings.contains(key))
            value = t.settings.at(key);
        else {
            const bool exposed = key.starts_with("INTERFACE_");
            const auto name = exposed ? key.substr(10) : key;
            const auto &props = exposed ? t.exposed : t.own;
            if (props.values.contains(name)) {
                Strings all;
                for (const auto &piece : props.get(name))
                    all.push_back(piece.value);
                // Preserve the previous get_target_property empty-list behavior.
                if (general || !all.empty())
                    value = join(all, ";");
            }
        }
        if (general && a.size() == 6)
            sc.put(a[0], value.has_value() ? "1" : "0");
        else if (value.has_value())
            sc.put(a[0], *value);
        else if (general)
            sc.vars.erase(a[0]);
        else
            sc.put(a[0], a[0] + "-NOTFOUND");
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
                        "LANGUAGE",        "HEADER_FILE_ONLY", "SKIP_PRECOMPILE_HEADERS"};
                    if (!allowed.contains(key))
                        at.error("unsupported source property " + key, "property");
                    auto &bucket = perFile[ctx.file(sc.dir, name, at)];
                    if (key == "LANGUAGE" || key == "HEADER_FILE_ONLY")
                        assign_source_scalar(bucket, key, v, at, sc.dir, false);
                    else {
                        bucket.values.erase(key);
                        bucket.add(key, key == "SKIP_PRECOMPILE_HEADERS" ? Strings{v} : list(v), at, sc.dir);
                    }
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
            else if (a[0] == "TEST")
                test_properties(*this, id, {key, v}, at, append, !append && i + 2 == a.size());
            else if (a[0] == "SOURCE" && (key == "LANGUAGE" || key == "HEADER_FILE_ONLY")) {
                auto &bucket = perFile[ctx.file(sc.dir, id, at)];
                assign_source_scalar(bucket, key, v, at, sc.dir, append);
            } else if (a[0] == "SOURCE" &&
                     (key == "COMPILE_DEFINITIONS" || key == "COMPILE_OPTIONS" ||
                      key == "INCLUDE_DIRECTORIES" || key == "SKIP_PRECOMPILE_HEADERS")) {
                if (key == "SKIP_PRECOMPILE_HEADERS" && append)
                    at.error("cannot append a scalar source precompile policy", "property");
                auto &bucket = perFile[ctx.file(sc.dir, id, at)];
                if (!append)
                    bucket.values.erase(key);
                bucket.add(key, key == "SKIP_PRECOMPILE_HEADERS" ? Strings{v} : list(v), at, sc.dir);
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
        const bool expand_lists = named && pos < a.size() && a.back() == "COMMAND_EXPAND_LISTS";
        const size_t end = a.size() - (expand_lists ? 1 : 0);
        for (; pos < end; ++pos) {
            if (named && (a[pos] == "CONFIGURATIONS" || a[pos] == "WORKING_DIRECTORY" ||
                          a[pos] == "COMMAND_EXPAND_LISTS" || a[pos] == "BUILD_DEPENDS"))
                at.error("test option requires a manual contract: " + a[pos], "test");
            if (credential(a[pos]) || a[pos].contains(u8(ctx.root)))
                at.error("nonportable test argument", "test");
            const auto value = expr(a[pos], at, "TEST");
            auto pieces = expand_lists ? list(value, true) : Strings{value};
            for (auto &piece : pieces) {
                if (credential(piece) || piece.contains(u8(ctx.root)))
                    at.error("nonportable evaluated test argument", "test");
                if (test.args.size() >= 4096)
                    at.error("expanded test arguments exceed native argv limit", "limit");
                test.args.push_back(std::move(piece));
            }
        }
        tests.emplace(label, TestCase{exe, test, sc.dir, {}});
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
