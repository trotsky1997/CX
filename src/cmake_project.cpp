// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include "cmake_presets.hpp"
#include "upstream.hpp"
#include <array>
namespace cx::migration::cmake {
bool known(const string &id) {
    static const std::set<string> names = {"if",
                                           "else",
                                           "elseif",
                                           "endif",
                                           "while",
                                           "endwhile",
                                           "foreach",
                                           "endforeach",
                                           "function",
                                           "endfunction",
                                           "macro",
                                           "endmacro",
                                           "block",
                                           "endblock",
                                           "include_guard",
                                           "break",
                                           "continue",
                                           "return",
                                           "set",
                                           "unset",
                                           "option",
                                           "cmake_dependent_option",
                                           "cmake_parse_arguments",
                                           "cmake_path",
                                           "math",
                                           "string",
                                           "list",
                                           "cmake_minimum_required",
                                           "cmake_policy",
                                           "project",
                                           "enable_language",
                                           "message",
                                           "include",
                                           "add_subdirectory",
                                           "find_package",
                                           "file",
                                           "configure_file",
                                           "check_c_compiler_flag",
                                           "check_cxx_compiler_flag",
                                           "check_c_source_compiles",
                                           "check_cxx_source_compiles",
                                           "check_type_size",
                                           "check_function_exists",
                                           "check_symbol_exists",
                                           "check_cxx_symbol_exists",
                                           "check_include_file",
                                           "check_include_file_cxx",
                                           "get_filename_component",
                                           "add_executable",
                                           "add_library",
                                           "target_compile_features",
                                           "target_compile_options",
                                           "target_precompile_headers",
                                           "target_compile_definitions",
                                           "target_include_directories",
                                           "target_link_libraries",
                                           "target_link_options",
                                           "target_sources",
                                           "include_directories",
                                           "add_definitions",
                                           "add_compile_definitions",
                                           "add_compile_options",
                                           "add_link_options",
                                           "link_libraries",
                                           "get_target_property",
                                           "get_test_property",
                                           "get_directory_property",
                                           "get_property",
                                           "set_target_properties",
                                           "set_property",
                                           "set_source_files_properties",
                                           "enable_testing",
                                           "add_test",
                                           "set_tests_properties",
                                           "install",
                                           "source_group",
                                           "mark_as_advanced",
                                           "add_custom_target",
                                           "add_custom_command",
                                           "add_dependencies",
                                           "execute_process",
                                           "try_compile",
                                           "try_run"};
    return names.contains(id);
}
namespace {
void project_version(Scope &sc, const string &prefix, const string &version, const Location &at) {
    auto v = split(version, '.', true);
    if (v.size() > 4)
        at.error("invalid project version", "value");
    if (!version.empty())
        for (auto &field : v)
            number(field, at, 0, 2147483647);
    sc.put(prefix + "_VERSION", version);
    size_t i = 0;
    for (auto name : {"MAJOR", "MINOR", "PATCH", "TWEAK"}) {
        sc.put(prefix + "_VERSION_" + name, i < v.size() ? v[i] : "");
        ++i;
    }
}
// A mapping replaces package discovery, never the requested numeric lower bound.
// The person providing the mapping owns the ABI compatibility decision.
void mapped_version(Scope &sc, const Strings &args, const string &version, const Location &at,
                    Context &ctx) {
    auto parse = [&](const string &text) {
        std::array<int, 4> fields{};
        auto parts = split(text, '.', true);
        if (parts.size() > fields.size())
            at.error("unsupported package version expression", "package");
        for (size_t i = 0; i < parts.size(); ++i) {
            if (parts[i].empty() || parts[i].size() > 9 ||
                parts[i].find_first_not_of("0123456789") != string::npos)
                at.error("mapped package needs a fixed dotted numeric version", "package");
            fields[i] = number(parts[i], at, 0, 999999999);
        }
        return fields;
    };
    bool requested =
        args.size() > 1 && !args[1].empty() && args[1].front() >= '0' && args[1].front() <= '9';
    bool exact = false;
    for (size_t i = requested ? 2 : 1; i < args.size(); ++i) {
        if (args[i] == "EXACT" && requested)
            exact = true;
        else if (args[i] != "REQUIRED" && args[i] != "CONFIG" && args[i] != "MODULE" &&
                 args[i] != "QUIET" && args[i] != "NO_MODULE" && args[i] != "GLOBAL")
            at.error("find_package component or search options require an explicit compatible "
                     "package contract",
                     "package");
    }
    auto value = version.substr(0, version.find('#'));
    if (requested) {
        auto actual = parse(value), wanted = parse(args[1]);
        if (actual < wanted || (exact && actual != wanted))
            at.error("registry version " + value + " does not satisfy find_package(" + args[0] +
                         " " + args[1] + (exact ? " EXACT)" : ")"),
                     "package");
        ctx.note("The mapping for " + args[0] +
                 " satisfies the requested numeric version. Check ABI compatibility separately.");
    }
    if (!value.empty() && value.find_first_not_of("0123456789.") == string::npos) {
        auto key = args[0] + "_VERSION";
        if (sc.vars.contains(key) && !sc.value(key).empty() && sc.value(key) != value)
            at.error("conflicting versions for mapped package " + args[0], "package");
        project_version(sc, args[0], value, at);
        sc.put(key + "_COUNT", std::to_string(split(value, '.').size()));
    }
}
void language(Scope &sc, const string &name, const Location &at) {
    if (name != "CXX" && name != "C" && name != "NONE")
        at.error("unsupported enabled language " + name, "language");
    if (name != "NONE")
        sc.put("CMAKE_" + name + "_COMPILER_LOADED", "1");
}
void project(Project &p, Scope &sc, const Strings &a, const Location &at) {
    expect(a, 1, at, "project");
    auto id = a[0];
    string version, title, url;
    Strings languages;
    for (size_t i = 1; i < a.size(); ++i) {
        if (a[i] == "VERSION" || a[i] == "DESCRIPTION" || a[i] == "HOMEPAGE_URL") {
            expect(a, i + 2, at, "project");
            (a[i] == "VERSION" ? version : a[i] == "DESCRIPTION" ? title : url) = a[i + 1];
            ++i;
        } else if (a[i] != "LANGUAGES")
            languages.push_back(a[i]);
    }
    if (languages.empty())
        languages = {"C", "CXX"};
    for (auto &lang : languages)
        language(sc, lang, at);
    const bool root = sc.dir == p.top.dir && sc.binary == p.top.binary;
    sc.put("PROJECT_NAME", id);
    for (auto &prefix : Strings{"PROJECT", id}) {
        sc.put(prefix + "_SOURCE_DIR", u8(sc.dir));
        sc.put(prefix + "_BINARY_DIR", u8(sc.binary));
        sc.put(prefix + "_IS_TOP_LEVEL", root && !p.ctx.consumer.selected() ? "ON" : "OFF");
        sc.put(prefix + "_DESCRIPTION", title);
        sc.put(prefix + "_HOMEPAGE_URL", url);
        project_version(sc, prefix, version, at);
    }
    if (root && !p.ctx.consumer.selected()) {
        p.top_project = true;
        sc.put("CMAKE_PROJECT_NAME", id);
        sc.put("CMAKE_PROJECT_DESCRIPTION", title);
        sc.put("CMAKE_PROJECT_HOMEPAGE_URL", url);
        project_version(sc, "CMAKE_PROJECT", version, at);
        if (!p.ctx.project.empty() && p.ctx.project != id)
            at.error("project name varies between profiles", "matrix");
        p.ctx.project = id;
        if (!version.empty()) {
            auto v = split(version, '.');
            if (v.size() == 4)
                p.ctx.note("CMake project " + id +
                           " has a fourth version component. "
                           "The script sees all four components. CX package versions use the "
                           "first three.");
            v.resize(3, "0");
            auto normalized = join(v, ".");
            if (!p.ctx.version.empty() && p.ctx.version != normalized)
                at.error("project version varies between profiles", "matrix");
            p.ctx.version = normalized;
        }
    }
}
} // namespace
bool Project::packages(Scope &sc, const string &cmd, const Strings &a, const Location &at) {
    if (cmd == "add_subdirectory") {
        expect(a, 1, at, cmd);
        auto directory = [](Path p) {
            p = p.lexically_normal();
            return !p.has_filename() && p != p.root_path() ? p.parent_path() : p;
        };
        const auto dir = directory(sc.dir / path(a[0]));
        if (a[0].empty() || !ctx.available(dir, at, true))
            at.error("subdirectory does not exist", "missing");
        Scope child = sc;
        child.parent = &sc;
        child.dir = dir;
        size_t i = 1;
        if (i < a.size() && !a[i].empty() && a[i] != "EXCLUDE_FROM_ALL" && a[i] != "SYSTEM") {
            child.binary = directory(sc.binary / path(a[i++]));
        } else {
            // A source outside this directory needs an explicit binary
            // directory, even when it is still inside the allowed tree.
            const auto relative = dir.lexically_relative(sc.dir);
            if (relative.empty() || relative.has_root_path() || *relative.begin() == "..")
                at.error("an out-of-tree source needs an explicit binary subdirectory", "path");
            child.binary = directory(sc.binary / relative);
        }
        if (child.binary != fs::weakly_canonical(child.binary) || !inside(top.binary, child.binary))
            at.error("binary subdirectory outside virtual build root or through a symlink", "path");
        auto bin = u8(child.binary.lexically_relative(top.binary));
        if (bin != ".")
            local(top.binary, bin, "binary subdirectory");
#ifdef _WIN32
        bin = lower(bin);
#endif
        if (bin == "." || !binary_directories.insert(bin).second)
            at.error("binary directory already assigned by add_subdirectory()", "duplicate");
        for (; i < a.size(); ++i) {
            if (a[i] == "EXCLUDE_FROM_ALL")
                child.exclude = true;
            else if (a[i] == "SYSTEM")
                child.put("CMAKE_SYSTEM", "TRUE");
            else
                at.error("unsupported add_subdirectory() argument " + a[i]);
        }
        child.put("CMAKE_CURRENT_SOURCE_DIR", u8(child.dir));
        child.put("CMAKE_CURRENT_BINARY_DIR", u8(child.binary));
        run(child, dir / "CMakeLists.txt", at);
        directory_children[sc.binary].push_back(u8(child.dir));
        capture_current_include_setting(child, models);
        for (auto &[key, v] : cache)
            sc.vars.try_emplace(key, v);
        return true;
    }
    if (cmd == "include") {
        expect(a, 1, at, cmd);
        string name = a[0], output;
        bool optional = false, found = true;
        for (size_t i = 1; i < a.size(); ++i) {
            if (a[i] == "OPTIONAL")
                optional = true;
            else if (a[i] == "RESULT_VARIABLE") {
                expect(a, i + 2, at, cmd);
                output = a[++i];
            } else if (a[i] != "NO_POLICY_SCOPE")
                at.error("unsupported include() argument " + a[i]);
        }
        std::vector<Path> files;
        if (!path(name).is_absolute() && path(name).extension().empty())
            for (auto &dir : list(sc.value("CMAKE_MODULE_PATH")))
                files.push_back(sc.dir / path(dir) / path(name + ".cmake"));
        files.push_back(sc.dir / path(name));
        Path chosen;
        for (auto &input : files)
            if (ctx.available(input, at)) {
                chosen = input.lexically_normal();
                break;
            }
        if (!chosen.empty())
            run(sc, chosen, at);
        else if (name == "CTest") {
            if (!sc.vars.contains("BUILD_TESTING"))
                sc.put("BUILD_TESTING", "ON");
            if (truth(sc.value("BUILD_TESTING")))
                testing = true;
        } else if (name == "GNUInstallDirs") {
            // Derive directory strings lexically. Never inspect an installation
            // on the host. A different distro layout can be selected with -D.
            sc.vars.try_emplace("CMAKE_INSTALL_PREFIX",
                                truth(sc.value("WIN32"))
                                    ? "C:/Program Files/" + sc.value("PROJECT_NAME")
                                    : "/usr/local");
            const auto prefix = sc.value("CMAKE_INSTALL_PREFIX");
            for (auto &[id, value] : Variables{{"BINDIR", "bin"},
                                               {"LIBDIR", "lib"},
                                               {"INCLUDEDIR", "include"},
                                               {"DATADIR", "share"},
                                               {"DATAROOTDIR", "share"},
                                               {"DOCDIR", "share/doc/" + sc.value("PROJECT_NAME")}}) {
                auto key = "CMAKE_INSTALL_" + id;
                sc.vars.try_emplace(key, value);
                auto dir = sc.value(key);
                if (prefix == "/" && !dir.starts_with("/") && !dir.starts_with("usr/"))
                    sc.put(key, dir = "usr/" + dir);
                const bool absolute = dir.starts_with("/") ||
                                      (dir.size() > 2 && dir[1] == ':' && dir[2] == '/');
                sc.put("CMAKE_INSTALL_FULL_" + id,
                       absolute ? dir : u8((path(prefix) / path(dir)).lexically_normal()));
            }
        } else if (name == "CMakeParseArguments" || name == "CMakeDependentOption" ||
                   name == "CheckCXXCompilerFlag" || name == "CheckCCompilerFlag" ||
                   name == "CheckIncludeFile" || name == "CheckSymbolExists" ||
                   name == "CheckFunctionExists" ||
                   name == "CheckCXXSymbolExists" || name == "CMakePackageConfigHelpers" ||
                   name == "CheckTypeSize" || name == "CheckCSourceCompiles" ||
                   name == "CheckCXXSourceCompiles" || name == "CheckIncludeFileCXX" ||
                   (ctx.consumer.selected() && name == "CPack")) {
            knownPackages.insert(name);
        } else if (optional)
            found = false;
        else
            at.error("missing include or unsupported built-in module " + name, "include");
        if (!output.empty())
            sc.put(output, found ? (chosen.empty() ? name : u8(chosen)) : "NOTFOUND");
        return true;
    }
    if (cmd == "get_directory_property" ||
        (cmd == "get_property" && a.size() >= 2 && a[1] == "DIRECTORY")) {
        const bool general = cmd == "get_property";
        if ((general && (a.size() != 4 || a[2] != "PROPERTY")) ||
            (!general && a.size() != 2) || a[0].empty())
            at.error("expected a property of the current directory", "property");
        if (a.back() == "PARENT_DIRECTORY") {
            // A function or block introduces a variable scope but no directory.
            auto parent = sc.parent;
            while (parent && parent->dir == sc.dir)
                parent = parent->parent;
            sc.put(a[0], parent ? u8(parent->dir)
                                : ctx.consumer.selected() ? top.value("CMAKE_SOURCE_DIR") : "");
        } else if (a.back() == "SOURCE_DIR")
            sc.put(a[0], u8(sc.dir));
        else if (a.back() == "BINARY_DIR")
            sc.put(a[0], u8(sc.binary));
        else
            at.error("unsupported directory property " + a.back(), "property");
        return true;
    }
    if (cmd == "get_property") {
        if (a.size() >= 2 && (a[1] == "TARGET" || a[1] == "TEST"))
            return targets(sc, cmd, a, at);
        if (a.size() == 4 && a[1] == "GLOBAL" && a[2] == "PROPERTY" &&
            a[3] == "GENERATOR_IS_MULTI_CONFIG") {
            // CX evaluates each configuration in its own single-config context.
            sc.put(a[0], "0");
            return true;
        }
        at.error("unsupported get_property() query", "property");
    }
    if (cmd == "find_package") {
        expect(a, 1, at, cmd);
        bool required = std::find(a.begin(), a.end(), "REQUIRED") != a.end();
        auto &name = a.front();
        bool mapped = false;
        for (auto &[alias, import] : ctx.imports.items()) {
            if (import.at("package") != name)
                continue;
            auto target = import.at("target").get<string>();
            if (models.contains(target) && models.at(target).kind != "import")
                at.error("mapping conflicts with target " + target, "package");
            mapped_version(sc, a, coordinate(import.at("dependency").get<string>()).version, at,
                           ctx);
            Model ref;
            ref.at = at;
            ref.name = target;
            ref.kind = "import";
            ref.dir = sc.dir;
            if (!models.contains(target)) directory_imported_targets[sc.binary].push_back(target);
            models[target] = std::move(ref);
            sc.put(name + "_FOUND", "TRUE");
            sc.put(upper(name) + "_FOUND", "TRUE");
            mapped = true;
        }
        if (mapped)
            return true;
        if (name == "Threads") {
            sc.put("Threads_FOUND", "TRUE");
            sc.put("CMAKE_THREAD_LIBS_INIT", "-pthread");
            sc.put("CMAKE_USE_PTHREADS_INIT", "1");
            knownPackages.insert("Threads::Threads");
            if (!models.contains("Threads::Threads")) {
                Model t;
                t.name = "Threads::Threads";
                t.kind = "interface";
                t.at = at;
                t.dir = sc.dir;
                t.exposed.add("COMPILE_OPTIONS", {"-pthread"}, at, sc.dir);
                t.exposed.add("LINK_OPTIONS", {"-pthread"}, at, sc.dir);
                models.emplace(t.name, t);
                directory_imported_targets[sc.binary].push_back(t.name);
            }
        } else if (required)
            at.error("find_package(" + name + ") needs an explicit CX dependency mapping",
                     "package");
        else {
            sc.put(name + "_FOUND", "FALSE");
            sc.put(upper(name) + "_FOUND", "FALSE");
            ctx.note("Optional package " + name +
                     " was treated as unavailable. Host package search is disabled.");
        }
        return true;
    }
    if (cmd == "check_symbol_exists" || cmd == "check_cxx_symbol_exists") {
        expect(a, 3, at, cmd);
        if (a.size() != 3 || a[2].empty())
            at.error("expected symbol, headers and result variable", "syntax");
        if (!sc.vars.contains(a[2])) {
            if (!ctx.consumer.selected())
                at.error("symbol probe requires an explicit -D" + a[2] + "=ON or OFF", "probe");
            // The package is built without optional capabilities unless
            // selected explicitly. Never execute a probe on the host.
            sc.put(a[2], "OFF");
            ctx.selections[a[2]] = "OFF";
        }
        return true;
    }
    if (cmd == "check_type_size") {
        expect(a, 2, at, cmd);
        if (a.size() != 2 || a[1].empty())
            at.error("expected a type and a size variable", "probe");
        auto key = "HAVE_" + a[1];
        if (!sc.vars.contains(a[1])) {
            if (!ctx.consumer.selected())
                at.error("size probe requires an explicit -D" + a[1] + "=<bytes>", "probe");
            // Do not guess a target ABI or infer the existence of an extension type.
            sc.put(a[1], "");
            ctx.selections[a[1]] = "";
        }
        auto value = sc.value(a[1]);
        if (!value.empty())
            (void)number(value, at, 1, 2147483647);
        sc.put(key, value.empty() ? "OFF" : "ON");
        if (ctx.consumer.selected())
            ctx.selections[key] = sc.value(key);
        return true;
    }
    if (cmd == "check_cxx_compiler_flag" || cmd == "check_c_compiler_flag" ||
        cmd == "check_include_file" || cmd == "check_include_file_cxx" ||
        cmd == "check_function_exists" ||
        cmd == "check_c_source_compiles" || cmd == "check_cxx_source_compiles") {
        expect(a, 2, at, cmd);
        if (a.size() != 2 || a[1].empty())
            at.error("expected a probe and a result variable", "probe");
        if (!sc.vars.contains(a[1])) {
            if (!ctx.consumer.selected())
                at.error("compiler probe requires an explicit -D" + a[1] + "=ON or OFF", "probe");
            // These C headers are present in the CX Linux and UCRT64 sysroots.
            // Treat unmodelled optional extensions as absent. No try_compile.
            static const std::set<string> headers = {
                "assert.h", "ctype.h",  "errno.h",  "float.h",  "inttypes.h", "limits.h",
                "locale.h", "math.h",   "setjmp.h", "signal.h", "stdarg.h",   "stdbool.h",
                "stddef.h", "stdint.h", "stdio.h",  "stdlib.h", "string.h",   "time.h",
                "unistd.h", "wchar.h",  "wctype.h"};
            bool present = (cmd == "check_include_file" || cmd == "check_include_file_cxx") &&
                           headers.contains(a[0]);
            sc.put(a[1], present ? "ON" : "OFF");
            ctx.selections[a[1]] = sc.value(a[1]);
        }
        return true;
    }
    return false;
}
void Project::command(Scope &sc, const Command &cmd, const Strings &a) {
    auto &name = cmd.name;
    auto &at = cmd.at;
    if (name == "project") {
        project(*this, sc, a, at);
        return;
    }
    if (name == "cmake_minimum_required") {
        expect(a, 2, at, name);
        if (a[0] != "VERSION")
            at.error("cmake_minimum_required requires VERSION", "syntax");
        auto required = a[1].substr(0, a[1].find("..."));
        sc.put("CMAKE_MINIMUM_REQUIRED_VERSION", required);
        auto v = split(required, '.');
        if (v.empty() || number(v[0], at, 0, 999) > 3 ||
            (v[0] == "3" && v.size() > 1 && number(v[1], at, 0, 999) > 31))
            ctx.note("Project requests CMake " + required +
                     ". The interpreter models a 3.31 subset.");
        return;
    }
    if (name == "cmake_policy") {
        if (a.empty() || a[0] == "GET" || a.back() == "OLD")
            at.error("legacy or queried CMake policies require review", "policy");
        return;
    }
    if (name == "enable_language") {
        for (auto &id : a)
            language(sc, id, at);
        return;
    }
    if (name == "source_group" || name == "mark_as_advanced")
        return;
    if (name == "message") {
        if (!a.empty() && (a[0] == "FATAL_ERROR" || a[0] == "SEND_ERROR"))
            at.error("project issued " + a[0], "project");
        return;
    }
    if (name == "add_custom_command" || name == "add_custom_target") {
        custom_command(sc, name, a, at);
        return;
    }
    if (name == "execute_process" || name == "try_compile" || name == "try_run" ||
        name == "externalproject_add" || name.starts_with("fetchcontent_")) {
        at.error("cannot statically translate " + name +
                     "(). No upstream command was executed. Use a declarative source or an "
                     "explicit configuration.",
                 "command");
    }
    if (variables(sc, name, a, at) || files(sc, name, a, at) || packages(sc, name, a, at) ||
        targets(sc, name, a, at))
        return;
    at.error("unsupported CMake command " + name + "()", "command");
}
} // namespace cx::migration::cmake
namespace cx::migration {
std::vector<Graph> parse_cmake(Context &ctx) { return parse_cmake(ctx, {}); }
std::vector<Graph> parse_cmake(Context &ctx, const PresetChoices &presets) {
    Strings profiles = {"Debug", "Release"};
    auto config = ctx.opts.profile;
    if (ctx.overrides.contains("CMAKE_BUILD_TYPE")) {
        auto value = ctx.overrides.at("CMAKE_BUILD_TYPE");
        if (!config.empty() && lower(config) != lower(value))
            Location{ctx.entry}.error("--config conflicts with -DCMAKE_BUILD_TYPE", "config");
        config = value;
    }
    if (!config.empty()) {
        profiles.clear();
        for (string mode : {"Debug", "Release", "RelWithDebInfo", "MinSizeRel"})
            if (lower(config) == lower(mode))
                profiles.push_back(mode);
        if (profiles.empty())
            Location{ctx.entry}.error("unknown CMake profile " + config, "config");
    }
    if (!presets.empty()) {
        profiles.clear();
        for (const auto &[name, _] : presets)
            profiles.push_back(name);
    }
    const auto original = ctx.overrides;
    return evaluate_profiles(ctx, profiles, [&](const string &profile) {
        if (!presets.empty())
            ctx.overrides = presets.at(profile).cache;
        cmake::Project p(ctx, profile);
        if (!presets.empty()) {
            ctx.overrides = original;
            p.top.put("CMAKE_GENERATOR", presets.at(profile).generator);
        }
        Location start{ctx.entry};
        p.run(p.top, ctx.root / path(ctx.entry), start);
        cmake::capture_current_include_setting(p.top, p.models);
        if (p.top.value("CMAKE_BUILD_TYPE") != profile)
            start.error(
                "CMAKE_BUILD_TYPE changed during interpretation. Select --config explicitly.",
                "config");
        if (ctx.version.empty() && !ctx.project.empty()) {
            auto candidate = p.top.value(ctx.project + "_VERSION");
            auto parts = split(candidate, '.', true);
            if (parts.size() == 3 && std::all_of(parts.begin(), parts.end(), [](auto &s) {
                    return !s.empty() && s.size() <= 9 &&
                           s.find_first_not_of("0123456789") == string::npos;
                }))
                ctx.version = candidate;
        }
        return p.lower_graph();
    });
}
} // namespace cx::migration
