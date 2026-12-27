// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"

namespace cx::migration::cmake {
namespace {
struct Depth {
    int &level;
    Depth(int &n, const Location &at) : level(n) {
        if (++n > 96)
            at.error("CMake call depth exceeded", "limit");
    }
    ~Depth() { --level; }
};
void set_args(Scope &scope, const Function &function, const Strings &a) {
    scope.put("ARGC", std::to_string(a.size()));
    scope.put("ARGV", join(a, ";"));
    scope.put("ARGN", join(slice(a, function.params.size()), ";"));
    for (size_t i = 0; i < a.size(); ++i) {
        scope.put("ARGV" + std::to_string(i), a[i]);
        if (i < function.params.size())
            scope.put(function.params[i], a[i]);
    }
}
Strings iterator_values(const Strings &a, const Scope &sc, const Location &at) {
    if (a.size() < 2)
        return {};
    Strings out;
    if (a[1] == "RANGE") {
        expect(a, 3, at, "foreach(RANGE)");
        if (a.size() > 5)
            at.error("bad foreach range", "syntax");
        auto integer = [&](int i) { return number(a[i], at, -1000000000, 1000000000); };
        int start = a.size() == 3 ? 0 : integer(2), end = integer(a.size() == 3 ? 2 : 3);
        int step = a.size() == 5 ? integer(4) : start <= end ? 1 : -1;
        if (step == 0 || (end - start > 0 && step < 0) || (end - start < 0 && step > 0))
            at.error("inconsistent foreach step", "syntax");
        for (int i = start; step > 0 ? i <= end : i >= end; i += step) {
            if (out.size() >= 100000)
                at.error("foreach range exceeds limit", "limit");
            out.push_back(std::to_string(i));
        }
    } else if (a[1] == "IN") {
        bool lists = false, selected = false;
        for (size_t i = 2; i < a.size(); ++i) {
            if (a[i] == "LISTS" || a[i] == "ITEMS") {
                lists = a[i] == "LISTS";
                selected = true;
            } else if (!selected)
                at.error("foreach(IN) expects LISTS or ITEMS");
            else if (lists)
                extend(out, list(sc.value(a[i])));
            else
                out.push_back(a[i]);
        }
    } else
        out = slice(a, 1);
    return out;
}
} // namespace
Project::Project(Context &context, string config)
    : ctx(context), profile(std::move(config)), cache(ctx.overrides) {
    // The invocation grants access to ctx.root. CMake's source directory
    // is the directory containing the entry list file, possibly nested.
    top.dir = (ctx.root / path(ctx.entry)).parent_path();
    top.binary = local(ctx.root, "cx-generated/" + profile, "CMake configuration directory");
    string root = u8(top.dir), binary = u8(top.binary);
    top.vars = {{"CMAKE_VERSION", "3.31.0"},
                {"CMAKE_MAJOR_VERSION", "3"},
                {"CMAKE_MINOR_VERSION", "31"},
                {"CMAKE_GENERATOR", "CX"},
                {"CMAKE_CXX_COMPILER_ID", "GNU"},
                {"CMAKE_C_COMPILER_ID", "GNU"},
                {"CMAKE_CXX_COMPILER_VERSION", "17.0"},
                {"CMAKE_C_COMPILER_VERSION", "17.0"},
                {"CMAKE_CXX_COMPILER", "cxc"},
                {"CMAKE_C_COMPILER", "cxc"},
                {"CMAKE_COMPILER_IS_GNUCXX", "1"},
                {"CMAKE_COMPILER_IS_GNUCC", "1"},
                {"CMAKE_SIZEOF_VOID_P", "8"},
                {"CMAKE_SYSTEM_PROCESSOR", "x86_64"},
                {"CMAKE_CXX_COMPILE_FEATURES",
                 "cxx_std_11;cxx_std_14;cxx_std_17;cxx_std_20;cxx_std_23;cxx_std_26"},
                {"CMAKE_C_COMPILE_FEATURES", "c_std_90;c_std_99;c_std_11;c_std_17;c_std_23"},
                {"CMAKE_CXX_STANDARD_DEFAULT", "23"},
                {"CMAKE_C_STANDARD_DEFAULT", "23"},
                {"CMAKE_SOURCE_DIR", root},
                {"CMAKE_CURRENT_SOURCE_DIR", root},
                {"CMAKE_BINARY_DIR", binary},
                {"CMAKE_CURRENT_BINARY_DIR", binary},
                {"CMAKE_STATIC_LIBRARY_PREFIX", "lib"},
                {"CMAKE_STATIC_LIBRARY_SUFFIX", ".a"},
                {"CMAKE_SHARED_LIBRARY_PREFIX", "lib"},
                {"CMAKE_SHARED_LIBRARY_SUFFIX", ".so"},
                {"CMAKE_EXECUTABLE_SUFFIX", ""},
                {"CMAKE_BUILD_TYPE", profile},
                {"PROJECT_IS_TOP_LEVEL", "ON"},
                {"CMAKE_CXX_FLAGS_DEBUG", "-g"},
                {"CMAKE_C_FLAGS_DEBUG", "-g"},
                {"CMAKE_CXX_FLAGS_RELEASE", "-O3 -DNDEBUG"},
                {"CMAKE_C_FLAGS_RELEASE", "-O3 -DNDEBUG"},
                {"CMAKE_CXX_FLAGS_RELWITHDEBINFO", "-O2 -g -DNDEBUG"},
                {"CMAKE_C_FLAGS_RELWITHDEBINFO", "-O2 -g -DNDEBUG"},
                {"CMAKE_CXX_FLAGS_MINSIZEREL", "-Os -DNDEBUG"},
                {"CMAKE_C_FLAGS_MINSIZEREL", "-Os -DNDEBUG"}};
#ifdef _WIN32
    top.put("WIN32", "1");
    top.put("MINGW", "1");
    top.put("CMAKE_SYSTEM_NAME", "Windows");
    top.put("CMAKE_EXECUTABLE_SUFFIX", ".exe");
    top.put("CMAKE_SHARED_LIBRARY_SUFFIX", ".dll");
#else
    top.put("UNIX", "1");
    top.put("LINUX", "1");
    top.put("CMAKE_SYSTEM_NAME", "Linux");
#endif
    top.put("CMAKE_HOST_SYSTEM_NAME", top.value("CMAKE_SYSTEM_NAME"));
    if (ctx.consumer.selected()) {
        const auto &target = *ctx.consumer.selected();
        bool win = target.os == "windows";
        if (!win && target.os != "linux")
            fail("migration-context", "unsupported CMake package target " + target.id);
        for (string key : {"WIN32", "MINGW", "UNIX", "LINUX"})
            top.vars.erase(key);
        top.put(win ? "WIN32" : "UNIX", "1");
        top.put(win ? "MINGW" : "LINUX", "1");
        top.put("CMAKE_SYSTEM_NAME", win ? "Windows" : "Linux");
        top.put("CMAKE_EXECUTABLE_SUFFIX", win ? ".exe" : "");
        top.put("CMAKE_SHARED_LIBRARY_SUFFIX", win ? ".dll" : ".so");
        top.put("CMAKE_SYSTEM_PROCESSOR",
                target.arch == "arm64" || target.arch == "aarch64" ? "aarch64" : "x86_64");
        top.put("CMAKE_CROSSCOMPILING", target.id == host().id ? "OFF" : "ON");
        top.put("CMAKE_SOURCE_DIR", u8(ctx.root.parent_path()));
        top.put("CMAKE_BINARY_DIR", u8(ctx.root.parent_path() / "build"));
        top.put("CMAKE_PROJECT_NAME", "cx_consumer");
        top.put("PROJECT_NAME", "cx_consumer");
        top.put("PROJECT_SOURCE_DIR", top.value("CMAKE_SOURCE_DIR"));
        top.put("PROJECT_BINARY_DIR", top.value("CMAKE_BINARY_DIR"));
        top.put("PROJECT_IS_TOP_LEVEL", "OFF");
        // The CX profile owns optimization, debug info and NDEBUG.
        for (string lang : {"C", "CXX"})
            for (string mode : {"DEBUG", "RELEASE"})
                top.put("CMAKE_" + lang + "_FLAGS_" + mode, "");
    }
    for (auto &[key, value] : cache) {
        static const std::set<string> fixed = {
            "CMAKE_BINARY_DIR",         "CMAKE_SOURCE_DIR",    "CMAKE_CURRENT_BINARY_DIR",
            "CMAKE_CURRENT_SOURCE_DIR", "CMAKE_SYSTEM_NAME",   "CMAKE_SYSTEM_PROCESSOR",
            "CMAKE_TOOLCHAIN_FILE",     "CMAKE_CXX_COMPILER",  "CMAKE_C_COMPILER",
            "CMAKE_CXX_COMPILER_ID",    "CMAKE_C_COMPILER_ID", "CMAKE_VERSION",
            "CMAKE_GENERATOR"};
        if (fixed.contains(key))
            fail("migration-context", "cannot override the interpreter's " + key);
        top.put(key, value);
    }
    cache["CMAKE_BUILD_TYPE"] = profile;
    top.put("CMAKE_BUILD_TYPE", profile);
    string generator =
        ctx.opts.candidates.empty() ? "the CX generator" : "the selected preset generator";
    ctx.note("CMake source evaluation in " + generator + " context, 3.31 language model, x86_64 " +
             top.value("CMAKE_SYSTEM_NAME") +
             ", CXC GNU-compatible flags. Compiler probes and external commands are disabled.");
}
Project::Action Project::run(Scope &sc, const Path &input, const Location &at) {
    auto file = input.lexically_normal();
    if (guard.contains(file))
        return done;
    if (!active.insert(file).second)
        at.error("recursive list file " + ctx.name(file), "cycle");
    if (!programs.contains(file))
        programs[file] = std::make_shared<Code>(parse(ctx.load(file, at), ctx.name(file)));
    Path prior = sc.source;
    auto prev_parent = sc.value("CMAKE_PARENT_LIST_FILE");
    sc.source = file;
    sc.put("CMAKE_PARENT_LIST_FILE", u8(prior));
    sc.put("CMAKE_CURRENT_LIST_FILE", u8(file));
    sc.put("CMAKE_CURRENT_LIST_DIR", u8(file.parent_path()));
    auto program = programs.at(file);
    auto outcome = execute(sc, program, 0, program->size());
    active.erase(file);
    sc.source = prior;
    sc.put("CMAKE_PARENT_LIST_FILE", prev_parent);
    sc.put("CMAKE_CURRENT_LIST_FILE", u8(prior));
    sc.put("CMAKE_CURRENT_LIST_DIR", u8(prior.parent_path()));
    if (outcome == stop || outcome == again)
        at.error("loop control outside loop", "scope");
    return done;
}
Project::Action Project::execute(Scope &sc, const Program &program, size_t begin, size_t end) {
    if (begin >= end)
        return done;
    const auto &code = *program;
    Depth limit(depth, code.at(begin).at);
    for (size_t i = begin; i < end;) {
        auto &c = code.at(i);
        auto &cmd = c.name;
        auto &at = c.at;
        ctx.tick(at);
        size_t start = i++;
        if (cmd == "if") {
            for (size_t k = start; k < c.end; k = code.at(k).next) {
                const auto &part = code.at(k);
                if (part.name == "else" || condition(sc, part)) {
                    auto a = execute(sc, program, k + 1, part.next);
                    if (a != done)
                        return a;
                    break;
                }
            }
            i = c.end + 1;
            continue;
        }
        if (cmd == "while") {
            while (condition(sc, c)) {
                ctx.tick(at);
                auto a = execute(sc, program, i, c.end);
                if (a == leave)
                    return leave;
                if (a == stop)
                    break;
            }
            i = c.end + 1;
            continue;
        }
        auto a = arguments(sc, c);
        if (cmd == "function" || cmd == "macro") {
            expect(a, 1, at, cmd);
            auto id = lower(a.front());
            if (known(id))
                at.error("built-in command replacement requires review");
            functions[id] = {program, start, slice(a, 1), sc.source};
            i = c.end + 1;
            continue;
        }
        if (cmd == "foreach") {
            expect(a, 1, at, cmd);
            string key = a.front(), old = sc.value(key);
            bool present = sc.vars.contains(key);
            Action flow = done;
            for (auto &v : iterator_values(a, sc, at)) {
                ctx.tick(at);
                sc.put(key, v);
                flow = execute(sc, program, i, c.end);
                if (flow == stop || flow == leave)
                    break;
            }
            if (present)
                sc.put(key, old);
            else
                sc.vars.erase(key);
            if (flow == leave)
                return leave;
            i = c.end + 1;
            continue;
        }
        if (cmd == "block") {
            if (!a.empty())
                at.error("block() arguments are unsupported");
            Scope nested = sc;
            nested.parent = &sc;
            auto action = execute(nested, program, i, c.end);
            if (action != done)
                return action;
            i = c.end + 1;
            continue;
        }
        if (cmd == "return") {
            if (!a.empty()) {
                if (!sc.parent || a.front() != "PROPAGATE")
                    at.error("incompatible return() arguments", "scope");
                for (auto &key : slice(a, 1)) {
                    if (sc.vars.contains(key))
                        sc.parent->put(key, sc.value(key));
                    else
                        sc.parent->vars.erase(key);
                }
            }
            return leave;
        }
        if (cmd == "break")
            return stop;
        if (cmd == "continue")
            return again;
        if (cmd == "include_guard") {
            if (a.size() > 1 || (!a.empty() && a.front() != "GLOBAL" && a.front() != "DIRECTORY"))
                at.error("invalid include_guard()", "syntax");
            if (!a.empty() && a.front() == "GLOBAL") {
                if (!guard.insert(sc.source).second)
                    return leave;
            } else {
                auto tag = "__cx_included_" + hash(u8(sc.source));
                if (sc.vars.contains(tag))
                    return leave;
                sc.put(tag, "1");
            }
            continue;
        }
        if (functions.contains(cmd)) {
            Function func = functions.at(cmd);
            const auto &def = func.code->at(func.index);
            expect(a, func.params.size(), at, cmd);
            if (def.name == "function") {
                Scope sub = sc;
                sub.parent = &sc;
                sub.put("CMAKE_CURRENT_FUNCTION", cmd);
                sub.put("CMAKE_CURRENT_FUNCTION_LIST_DIR", u8(func.file.parent_path()));
                sub.put("CMAKE_CURRENT_FUNCTION_LIST_FILE", u8(func.file));
                sub.put("CMAKE_CURRENT_FUNCTION_LIST_LINE", std::to_string(def.at.line));
                set_args(sub, func, a);
                auto flow = execute(sub, func.code, func.index + 1, def.end);
                if (flow != done && flow != leave)
                    at.error("loop control escaped function", "scope");
            } else {
                Scope local;
                set_args(local, func, a);
                auto expanded = std::make_shared<Code>(*func.code);
                for (auto j = func.index + 1; j < def.end; ++j)
                    for (auto &token : expanded->at(j).args)
                        if (token.form != Form::bracket)
                            for (auto &[key, value] : local.vars)
                                replace_all(token.text, "${" + key + "}", value);
                auto flow = execute(sc, expanded, func.index + 1, def.end);
                if (flow != done)
                    return flow;
            }
            continue;
        }
        command(sc, c, a);
    }
    return done;
}
} // namespace cx::migration::cmake
