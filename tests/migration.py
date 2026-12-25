#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Compile upstream build languages without invoking them. Exercise real native workspaces."""
import argparse
import base64
import zipfile
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import tomllib

HERE = Path(__file__).resolve().parents[1]
EXE = ".exe" if os.name == "nt" else ""


def write(root, name, content):
    p = root / name
    p.parent.mkdir(parents=True, exist_ok=True)
    p.write_text(content, encoding="utf-8")
    return p


def inventory(root):
    return {f.relative_to(root).as_posix(): hashlib.sha256(f.read_bytes()).hexdigest()
            for f in root.rglob("*") if f.is_file() and ".cx" not in f.relative_to(root).parts}


def native(root, package):
    return tomllib.loads((root / "cx-members" / package / "cx.toml").read_text("utf8"))["native"]


def targets(report, i=0):
    return {item["name"]: item for item in report["builds"][0]["configs"][i]["targets"]}


def registry_fixture(root):
    def write(path,text):
        path.parent.mkdir(exist_ok=True,parents=True)
        path.write_text(text)
    original=root/"original"
    mirror=root/"mirror"
    metadata=mirror/"modules/mathlib"
    write(metadata/"metadata.json",'{"versions":["1.0.0"]}\n')
    api=mirror/"payload.zip"
    with zipfile.ZipFile(api,"w",compression=zipfile.ZIP_DEFLATED) as zipped:
        zipped.writestr("include/value.hpp","#pragma once\nint get_value();\n")
        zipped.writestr("src/impl.cpp",'#include "value.hpp"\nint get_value(){return MEANING;}\n')
        zipped.writestr("tests/not.cpp","#error unrelated source\n")
    integrity="sha256-"+base64.b64encode(hashlib.sha256(api.read_bytes()).digest()).decode()
    write(metadata/"1.0.0/source.json",json.dumps({"url":"https://example.invalid/payload.zip","integrity":integrity}))
    write(metadata/"1.0.0/MODULE.bazel",'module(name="mathlib",version="1.0.0")\n')
    write(original/"CMakeLists.txt",'''cmake_minimum_required(VERSION 3.22)
project(consumer VERSION 1.0.1 LANGUAGES CXX)
find_package(Math 1.0 EXACT REQUIRED)
if(NOT Math_VERSION VERSION_EQUAL "1.0.0")
    message(FATAL_ERROR "wrong package version")
endif()
if(NOT TARGET Math::Math)
    message(FATAL_ERROR "missing target")
endif()
add_executable(cli main.cpp)
target_link_libraries(cli PRIVATE Math::Math)
''')
    write(original/"main.cpp",'''#include <value.hpp>
#include <cstdio>
int main(){std::printf("%d\\n",get_value());return get_value()!=42;}
''')
    rules='''[imports.calc]
package = "Math"
target = "Math::Math"
dependency = "bcr:mathlib@1.0.0"
[imports.calc.adapter]
includes = ["include"]
sources = ["src/impl.cpp"]
defines = ["MEANING=42"]
'''
    write(root/"rules.toml",rules)
    write(root/"n-rules.toml",rules.replace("Math::Math","-lmathlib"))
    write(root/"x-rules.toml",rules.replace("Math::Math","calc_api"))
    write(original/"xmake.lua",'''set_project("consumer")
set_version("1.0.1")
set_languages("cxx23")
add_requires("Math >=1.0.0 <2.0.0", {alias = "calc_api"})
add_requires("optional_api", {optional = true})
target("cli")
    set_kind("binary")
    add_files("main.cpp")
    if has_package("calc_api") then
        add_packages("calc_api")
    end
    if has_package("optional_api") then
        add_files("unavailable.cpp")
    end
''')
    write(original/"build.ninja",'''rule build
  command = c++ -std=c++23 $in -lmathlib -o $out
build cli@EXE@: build main.cpp
default cli@EXE@
'''.replace('@EXE@', EXE))
    return original,mirror,api


def xmake_fixture(root):
    write(root, "xmake.lua", r'''--[=[
This is a description. A call in a long comment does not run.
os.exec("touch escaped")
]=]
set_project("scores")
set_version("2.7.4")
set_languages("c11", "cxx20")
set_warnings("allextra")
add_rules("mode.debug", "mode.release")
option("trace")
    set_default(true)
    set_showmenu(true)
    add_defines("USE_TRACE=1")
option_end()
includes("packages/*")

local function pub(name, ...)
    local deps = {...}
    target(name, function()
        set_kind("static")
        add_files(path.join("src", name .. ".cpp"))
        add_deps(table.unpack(deps))
        add_defines("BUILD_" .. name:upper())
    end)
end
for _, item in ipairs({"left", "right"}) do
    pub(item, "base")
end

target("scores")
    set_kind("binary")
    add_deps("left", "right")
    add_files("main.cpp")
    add_options("trace")
    set_configdir("$(builddir)/cfg")
    set_configvar("WEIGHT", 4)
    set_configvar("BUILD_DEBUG", is_mode("debug"))
    add_configfiles("score.h.in")
    add_includedirs("$(builddir)/cfg")
    if is_mode("debug") then
        add_files("dev.cpp", {defines = {"LOCAL_VALUE=2"}})
    else
        add_files("release.c", {cflags = {"-DLOCAL_VALUE=3"}})
    end
    if is_plat("linux", "windows") and not is_cross() then
        add_defines("SUPPORTED_HOST")
    end
    for n = 1, 2 do
        add_defines(string.format("VALUE%d=%d", n, n * 2))
    end
''')
    write(root, "packages/core/xmake.lua", r'''
target("api")
    set_kind("headeronly")
    add_includedirs("include", {public = true})
    add_defines("API_VERSION=1", {interface = true})

target("base")
    set_kind("static")
    add_deps("api")
    add_includedirs("empty")
    add_files("src/**.cpp|bad.cpp|legacy/skip.cpp")
    remove_files("src/gone.cpp")
    add_files("src/*.c")
    add_defines("PRIVATE_BASE")
    add_defines("PUBLIC_BASE", {public = true})
    add_cflags("-DC_LANG")
    add_cxxflags("-DCPP_LANG")
''')
    write(root, "packages/core/include/api.hpp", r'''#pragma once
#if !defined(API_VERSION) || !defined(PUBLIC_BASE)
#error missing public interface
#endif
int base();
int left();
int right();
''')
    (root / "packages/core/empty").mkdir()
    write(root, "packages/core/src/number.c", r'''
#if !defined(C_LANG) || defined(CPP_LANG) || __STDC_VERSION__ != 201112L
#error C settings
#endif
int c_number(void) { return 8; }
''')
    write(root, "packages/core/src/nested/base.cpp", r'''#include "api.hpp"
#if !defined(PRIVATE_BASE) || !defined(CPP_LANG) || defined(C_LANG)
#error private settings
#endif
extern "C" int c_number();
int base() { return c_number() + API_VERSION; }
''')
    for excluded in ["bad.cpp", "legacy/skip.cpp", "gone.cpp"]:
        write(root, "packages/core/src/" + excluded, "#error removed source\n")
    for component in ["left", "right"]:
        write(root, f"src/{component}.cpp", f'''#include "api.hpp"
#if !defined(BUILD_{component.upper()}) || defined(PRIVATE_BASE)
#error private define leaked
#endif
int {component}() {{ return base(); }}
''')
    write(root, "score.h.in", r'''#pragma once
${define WEIGHT}
${define BUILD_DEBUG}
#define PROJECT_MAJOR ${VERSION_MAJOR}
''')
    write(root, "dev.cpp", 'extern "C" int increment() { return LOCAL_VALUE; }\n')
    write(root, "release.c", 'int increment(void) { return LOCAL_VALUE; }\n')
    write(root, "main.cpp", r'''#include "api.hpp"
#include "score.h"
#include <cstdio>
#if !defined(SUPPORTED_HOST) || defined(PRIVATE_BASE) || defined(BUILD_LEFT) || defined(LOCAL_VALUE)
#error use requirements
#endif
#if defined(NDEBUG) == defined(BUILD_DEBUG)
#error bad mode
#endif
#ifndef USE_TRACE
#define USE_TRACE 0
#endif
extern "C" int increment();
int main() {
    std::printf("%d\n", left() + right() + VALUE1 + VALUE2 + WEIGHT
                       + PROJECT_MAJOR + USE_TRACE + increment());
}
''')


def reference_xmake(exe, fixture, root, env, expected, name, check):
    # Opt-in differential test on a fresh copy of the authored fixture only.
    # No caller-provided project or migration input is ever run with Xmake.
    baseline = root / ("upstream " + name)
    shutil.copytree(fixture, baseline, ignore=shutil.ignore_patterns("build", ".cx"))
    for mode, output in expected.items():
        for command in [[exe, "f", "-c", "-y", "-m", mode], [exe, "-j2", name]]:
            run = subprocess.run(command, cwd=baseline, env=env, capture_output=True, timeout=180)
            if run.returncode:
                raise RuntimeError((command, run.stdout[-1500:], run.stderr[-800:]))
        program, = (baseline / "build").glob(f"*/*/{mode}/{name}{EXE}")
        proc = subprocess.run([program], cwd=baseline, env=env, capture_output=True,
                              timeout=30, check=True)
        check(proc.stdout.strip() == output.encode(), "Xmake reference " + name + " " + mode)


def check_ninja_static(root, args, env, call, verify, run_app, check):
    if sys.platform != "linux":
        return {"executed": False, "reason": "GNU ELF reference requires a Linux host"}
    source = root / "Ninja static search"
    write(source, "value.c", "int answer(void) { return 42; }\n")
    main = '#include <stdio.h>\nint answer(void); int main(void) { int n = answer(); printf("%d\\n", n); return n != 42; }\n'
    write(source, "main.c", main)
    (source / "prior").mkdir()
    (source / "lib").mkdir()
    template = """rule compile
  command = gcc -c $in -o $out
rule pack
  command = ar crs $out $in
rule link
  command = gcc @BEFORE@$in -Lprior -Llib -lvalue @AFTER@-o $out
build value.o: compile value.c
build main.o: compile main.c
build lib/libvalue.a: pack value.o
build inspect: link main.o | lib/libvalue.a
default inspect
"""
    def graph(before="", after=""):
        return write(source, "build.ninja", template.replace("@BEFORE@", before)
                     .replace("@AFTER@", after))

    shared = write(source, "lib/libvalue.so", "unreviewed shared shadow")
    for before, after in [("-static ", ""), ("", "-static ")]:
        graph(before, after)
        plan = call(source, "ninja")
        app = targets(plan)["inspect"]
        check(app["config"]["native"]["link"] == ["-static"] and app["linkOrder"] == ["value"],
              "global -static selects the declared archive before or after -l")
    for flag in ["", "-static-libgcc ", "-static-libstdc++ "]:
        graph(flag)
        call(source, "ninja", status=1, diagnostic="migration-link")
        check(True, "default and selective runtime static flags still detect shared shadow " + flag)
    for flag in ["-Bstatic", "-Bdynamic", "-Wl,-Bstatic", "-Wl,-Bdynamic", "-Wl,-static",
                 "-Xlinker -static", "--static", "-static-pie", "-l:libvalue.a"]:
        graph(flag + " ")
        call(source, "ninja", status=1, diagnostic="migration-option")
        check(True, "static lookup does not expand the accepted option language " + flag)
    entry = graph("-static ")
    original = entry.read_text()
    for old, new in [("main.o | lib/libvalue.a", "main.o"), ("-lvalue", "-lmissing")]:
        entry.write_text(original.replace(old, new))
        call(source, "ninja", status=1, diagnostic="migration-link")
        check(True, "static lookup still requires a declared archive input " + new)
    entry.write_text(original)
    baseline = inventory(source)
    candidate = root / "Ninja static candidate"
    exported = call(source, "ninja", "--out", candidate)
    check(not any(name.endswith(".so") for name in exported["probes"]) and
          "prior/libvalue.a" in exported["probes"] and
          native(candidate, "inspect")["link"] == ["-static"],
          "static receipt records eligible archive probes and retains the final driver option")
    verify(source, candidate)
    run_app(candidate, "inspect", "42", "--offline")
    shared.write_text("a changed, still ineligible shared shadow")
    prior_shared = write(source, "prior/libvalue.so", "earlier ineligible shared shadow")
    check(not call(source, "diff", candidate)["changed"],
          "new and changed shared files cannot invalidate a static plan")
    call(source, "ninja")
    shared.unlink()
    shared.symlink_to(root / "unused-shared-target")
    check(not call(source, "diff", candidate)["changed"],
          "an ineligible shared symlink cannot invalidate a static plan")
    call(source, "ninja")
    shared.unlink()
    shared.write_text("unreviewed shared shadow")
    prior_shared.unlink()
    call(source, "apply", candidate, "--plan", exported["plan"])
    call(source, "rollback", exported["plan"])
    check(inventory(source) == baseline, "static candidate applies and rolls back without source edits")
    earlier = write(source, "prior/libvalue.a", "undeclared earlier archive")
    check("probe/prior/libvalue.a" in call(source, "diff", candidate, status=1)["changed"],
          "an earlier archive still invalidates a static plan")
    call(source, "ninja", status=1, diagnostic="migration-link")
    call(source, "apply", candidate, "--plan", exported["plan"], status=1, diagnostic="migration")
    earlier.unlink()
    check(inventory(source) == baseline, "refused static archive cannot modify source files")
    if not args.generate:
        return {"executed": False, "reason": "Enable --generate for independent GNU link maps and programs"}

    # Independent references use only these fixed local sources. Never execute
    # the Ninja command strings or consume an unreviewed upstream toolchain.
    reference = root / "GNU static reference"
    write(reference, "main.c", main)
    write(reference, "value.c", "int answer(void) { return 42; }\n")
    write(reference, "other.c", "int answer(void) { return 7; }\n")
    (reference / "prior").mkdir()
    (reference / "lib").mkdir()
    cc = shutil.which("gcc", path=env.get("PATH"))
    ar = shutil.which("ar", path=env.get("PATH"))
    if not cc or not ar:
        raise RuntimeError("--generate GNU ELF references require gcc and ar in PATH")
    commands = []
    def run(argv, expected=0, extra=None):
        result = subprocess.run(list(map(str, argv)), cwd=reference, env=dict(env, **(extra or {})),
                                capture_output=True, timeout=120)
        commands.append({"argv": list(map(str, argv)), "exitCode": result.returncode})
        if result.returncode != expected:
            raise RuntimeError(("GNU static reference", argv, result.returncode, result.stderr[-800:]))
        return result.stdout.decode("utf8", "replace")
    compiler_version = run([cc, "--version"])
    archiver_version = run([ar, "--version"])
    linker_name = run([cc, "-print-prog-name=ld"]).strip()
    linker = linker_name if Path(linker_name).is_absolute() else shutil.which(linker_name, path=env.get("PATH"))
    if not linker:
        raise RuntimeError("cannot identify the GNU reference linker")
    linker_version = run([linker, "--version"])
    check("GNU ld" in linker_version, "the static reference uses actual GNU ld")
    run([cc, "-c", "main.c", "-o", "main.o"])
    run([cc, "-c", "value.c", "-o", "value.o"])
    run([cc, "-c", "other.c", "-o", "other.o"])
    run([ar, "crs", "lib/libvalue.a", "value.o"])
    run([cc, "-shared", "-fPIC", "other.c", "-o", "lib/libvalue.so"])
    cases = []
    for name, before, after, loaded, code, earlier in [
        ("dynamic-default", [], [], "lib/libvalue.so", 1, ""),
        ("static-leading", ["-static"], [], "lib/libvalue.a", 0, ""),
        ("static-trailing", [], ["-static"], "lib/libvalue.a", 0, ""),
        ("static-earlier-shared", ["-static"], [], "lib/libvalue.a", 0, "shared"),
        ("dynamic-earlier-shared", [], [], "prior/libvalue.so", 1, "shared"),
        ("static-earlier-archive", ["-static"], [], "prior/libvalue.a", 1, "archive"),
        ("selective-libgcc", ["-static-libgcc"], [], "lib/libvalue.so", 1, ""),
        ("selective-libstdcpp", ["-static-libstdc++"], [], "lib/libvalue.so", 1, ""),
    ]:
        if earlier == "shared":
            shutil.copyfile(reference / "lib/libvalue.so", reference / "prior/libvalue.so")
        elif earlier == "archive":
            run([ar, "crs", "prior/libvalue.a", "other.o"])
        executable = reference / name
        link_map = reference / (name + ".map")
        run([cc, *before, "main.o", "-Lprior", "-Llib", "-lvalue", *after,
             "-Wl,-Map," + str(link_map), "-o", executable])
        output = run([executable], code,
                     {"LD_LIBRARY_PATH": str(reference / "prior") + ":" + str(reference / "lib")})
        loads = [line.strip() for line in link_map.read_text().splitlines()
                 if line.startswith("LOAD ") and "libvalue" in line]
        check(loads == ["LOAD " + loaded] and output.strip() == ("42" if code == 0 else "7"),
              "GNU link map and executed value agree for " + name)
        cases.append({"name": name, "before": before, "after": after, "loaded": loaded,
                      "exitCode": code, "stdout": output.strip(),
                      "mapSha256": hashlib.sha256(link_map.read_bytes()).hexdigest()})
        if earlier:
            (reference / ("prior/libvalue.so" if earlier == "shared" else "prior/libvalue.a")).unlink()
    return {"executed": True, "compilerVersion": compiler_version, "archiverVersion": archiver_version,
            "linkerVersion": linker_version, "cases": cases, "commands": commands}


def check_presets(root, args, env, call, verify, run_app, check):
    # Static shared configure presets and existing command databases.
    suite = root / "Preset check"
    source = suite / "aurora"
    shutil.copytree(HERE / "examples/cmake-aurora", source,
                    ignore=shutil.ignore_patterns(".cx", "build"))
    base = source / "CMakePresets.json"
    original = base.read_bytes()
    config = ("--preset", "dev", "--preset", "prod")
    inputs = inventory(source)
    graph = call(source, "cmake", *config)
    view = graph["configurePresets"]
    check(not view["executed"] and not view["userPresets"] and
          view["binaryDirectory"] == "cx-generated" and
          view["inputs"] == {"CMakePresets.json": hashlib.sha256(original).hexdigest()} and
          [(p["configuration"], p["name"], p["ancestors"]) for p in view["selected"]] ==
          [("Debug", "dev", ["base"]), ("Release", "prod", ["base"])],
          "presets resolve inherited Debug and Release profiles")
    check(inventory(source) == inputs and not (suite / "out").exists(),
          "preset preview never creates configured binary directories")
    out = suite / "candidate"
    exported = call(source, "cmake", *config, "--out", out)
    check(exported["configurePresets"] == view and
          exported["configurations"] == ["Debug", "Release"] and
          not (suite / "out").exists() and not (out / "CMakePresets.json").exists(),
          "preset candidate is independent of CMake state")
    databases = []
    if args.generate:
        for name, profile in [("dev", "Debug"), ("prod", "Release")]:
            reference = suite / "out" / name
            query = reference / ".cmake/api/v1/query"
            query.mkdir(parents=True)
            for kind in ("codemodel-v2", "toolchains-v1"):
                (query / kind).touch()
            proc = subprocess.run(["cmake", "--preset", name], cwd=source, env=env,
                                  capture_output=True, timeout=300)
            if proc.returncode:
                raise RuntimeError((proc.returncode, proc.stdout[-320:], proc.stderr[-640:]))
            observed = call(source, "cmake", "--from-build", reference)
            check(observed["builds"][0]["configs"][0]["name"] == profile,
                  "File API observes the original " + name + " configuration")
            databases += ["--reference-commands", profile + "=" + str(reference / "compile_commands.json")]
    hidden = "preset-private-8731"
    write(source, "CMakeUserPresets.json", hidden + " invalid user JSON")
    check(call(source, "cmake", *config) == graph,
          "user presets are not loaded, even in a configured source tree")
    report = verify(source, out, *databases)
    checks = report["profiles"]
    check({key: row.get("configurePreset") for key, row in checks.items()} ==
          {"Debug": "dev", "Release": "prod"}, "verified presets remain identifiable")
    if args.generate:
        check(report["referenceCommandsPassed"] and
              all(r["referenceCommands"]["matched"] == 3 for r in checks.values()),
              "six generated C++ commands match actual migrated compilations")
    replay = call(source, "refresh", out, "--out", suite / "refreshed")
    check(replay["plan"] == exported["plan"] and replay["configurePresets"] == view,
          "refresh recovers both preset choices")
    single = call(source, "refresh", out, "--out", suite / "single", "--preset", "prod")
    check(single["configurations"] == ["Release"] and
          single["configurePresets"]["selected"][0]["name"] == "prod",
          "refresh can select a single preset")
    base.write_bytes(original + b"\n")
    check("source/CMakePresets.json" in call(source, "diff", out, status=1)["changed"],
          "shared preset digest invalidates the candidate")
    call(source, "apply", out, "--plan", exported["plan"], status=1, diagnostic="migration")
    base.write_bytes(original)
    for denied in [("xmake", "--preset", "dev"), ("ninja", "--preset", "dev"),
                   ("cmake", "--preset", "dev", "--from-build", suite / "unused"),
                   ("verify", out, "--preset", "dev")]:
        call(source, *denied, status=1, diagnostic="migration")
    for choice in [("base",), ("missing",), ("dev", "--preset", "dev"),
                   ("prod", "--config", "Debug"), ("dev", "--preset", "prod", "--preset", "prod")]:
        call(source, "cmake", "--preset", *choice, status=1, diagnostic="migration-preset")
    check(not (source / "cx.toml").exists(), "invalid choices cannot modify the source tree")
    fake = suite / "ambiguous" / ".cmake/api/v1/reply"
    write(fake, "index-20301231.json", '{"objects":[],"objects":["' + hidden + '"]}')
    denied = call(source, "cmake", "--from-build", suite / "ambiguous", status=1,
                  diagnostic="cmake")
    check("duplicate" in denied["error"]["message"] and hidden not in str(denied),
          "File API duplicate fields are rejected without revealing the entry")

    # Inherited preset conditions, command-line overrides and included files.
    suite = root / "Preset inheritance"
    source = suite / "input"
    nested = source / "tools"
    entry = "tools/CMakeLists.txt"
    preset_options = ("cmake", "--file", entry, "--preset", "ci", "-DVALUE=40")
    write(source, entry, r"""cmake_minimum_required(VERSION 3.24)
project(Selection VERSION 1.0.0 LANGUAGES C)
if(NOT GENERATOR STREQUAL CMAKE_GENERATOR OR NOT SELECTION STREQUAL "ci")
  message(FATAL_ERROR "preset identity mismatch")
endif()
if(NOT DECLARING STREQUAL CMAKE_SOURCE_DIR OR NOT SOURCE STREQUAL CMAKE_SOURCE_DIR OR
   NOT SUBDIR STREQUAL "tools")
  message(FATAL_ERROR "preset macro expansion mismatch")
endif()
if(DEFINED MASKED OR NOT SWITCH STREQUAL "TRUE" OR NOT TYPED STREQUAL "FALSE")
  message(FATAL_ERROR "typed or masked preset variables mismatch")
endif()
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_EXTENSIONS OFF)
add_executable(choice ../app.c)
target_compile_definitions(choice PRIVATE VALUE=${VALUE} OFFSET=${OFFSET})
configure_file(summary.in selected.txt @ONLY)
""")
    write(nested, "summary.in", "@SELECTION@ @OFFSET@ @VALUE@ @GENERATOR@\n")
    write(source, "app.c", r"""#include <stdio.h>
int main(void) { printf("%d\n", OFFSET + VALUE); return 0; }
""")
    cache = {"CMAKE_BUILD_TYPE": "Release", "CMAKE_EXPORT_COMPILE_COMMANDS": True,
             "VALUE": "10", "OFFSET": "2", "MASKED": "old", "SWITCH": True,
             "TYPED": {"type": "BOOL", "value": False}, "SELECTION": "${presetName}",
             "SOURCE": "${sourceDir}", "DECLARING": "${fileDir}",
             "SUBDIR": "${sourceDirName}", "GENERATOR": "${generator}"}
    control = {"type": "allOf", "conditions": [
        {"type": "equals", "lhs": "${presetName}", "rhs": "ci"},
        {"type": "matches", "string": "${hostSystemName}", "regex": "^(Linux|Windows)$"},
        {"type": "inList", "string": "${generator}", "list": ["Ninja"]},
        {"type": "not", "condition": {"type": "const", "value": False}}]}
    inherited = {"name": "base", "hidden": True, "generator": "Ninja", "condition": control,
                 "binaryDir": "${sourceDir}/../../reference", "cacheVariables": cache}
    fallback = {"name": "fallback", "hidden": True,
                "cacheVariables": {"OFFSET": "99", "MASKED": "older"}}
    shared = {"version": 5, "configurePresets": [inherited, fallback]}
    included = write(source, "shared/base.json", json.dumps(shared))
    choice = {"name": "ci", "inherits": ["base", "fallback"], "cacheVariables": {"MASKED": None}}
    selected = {"version": 5, "include": ["../shared/base.json"], "configurePresets": [choice]}
    main = write(nested, "CMakePresets.json", json.dumps(selected))
    before = inventory(source)
    out = suite / "candidate"
    plan = call(source, *preset_options, "--out", out)
    info = plan["configurePresets"]
    item, = info["selected"]
    check(item["name"] == "ci" and item["conditionChecked"] and
          item["ancestors"] == ["base", "fallback"] and item["commandLineOverrides"] == ["VALUE"] and
          "MASKED" not in item["cacheVariables"] and set(info["inputs"]) ==
          {"tools/CMakePresets.json", "shared/base.json"}, "preset ancestry, cache precedence and masking")
    summary = out / "cx-generated/selected.txt"
    check(summary.read_text(encoding="utf8") == "ci 2 40 Ninja\n" and
          not (suite / "reference").exists() and inventory(source) == before,
          "inherited CMake values, static binary directory and no source writes")
    reference = suite / "reference"
    databases = []
    if args.generate:
        proc = subprocess.run(["cmake", "--preset", "ci", "-DVALUE=40"], cwd=nested, env=env,
                              capture_output=True, timeout=300)
        if proc.returncode:
            raise RuntimeError((proc.returncode, proc.stdout[-320:], proc.stderr[-640:]))
        check(summary.read_bytes() == (reference / "selected.txt").read_bytes(),
              "original CMake agrees on expansion and inheritance")
        databases = ["--reference-commands", reference / "compile_commands.json"]
    verify(source, out, *databases)
    run_app(out, "choice", "42", "--release")
    wrong = suite / "other generator"
    write(wrong, "CMakeCache.txt", "CMAKE_HOME_DIRECTORY:INTERNAL=" + nested.as_posix() +
          "\nCMAKE_BUILD_TYPE:STRING=Release\nCMAKE_GENERATOR:INTERNAL=Other\n")
    denied = call(source, "verify", out, "--allow-build", "-j", "1", "--from-build", wrong,
                  status=1, diagnostic="migration", build=True)
    check("baseline generator" in denied["error"]["message"], "preset requires the selected generator")
    call(source, *preset_options, "-DCMAKE_PROJECT_INCLUDE=untrusted.cmake",
         status=1, diagnostic="migration-preset")
    cache["OFFSET"] = "3"
    included.write_text(json.dumps(shared), encoding="utf8")
    check("source/shared/base.json" in call(source, "diff", out, status=1)["changed"],
          "included preset edits invalidate exported plans")
    fresh = suite / "refreshed"
    replay = call(source, "refresh", out, "--out", fresh)
    check(replay["plan"] != plan["plan"] and
          (fresh / "cx-generated/selected.txt").read_text(encoding="utf8") == "ci 3 40 Ninja\n",
          "refresh re-evaluates inherited values and restores -D overrides")
    if args.generate:
        drift = call(source, "verify", fresh, "--allow-build", "-j", "1", *databases,
                     status=1, build=True)
        report = drift["profiles"]["Release"]["referenceCommands"]
        check(not drift["canStage"] and report["items"][0]["dimensions"] == ["definitions"],
              "stale compilation database exposes changed inherited macro")
    run_app(fresh, "choice", "43", "--release")

    def reject(preset, label, **changes):
        doc = dict(selected, configurePresets=[preset], **changes)
        main.write_text(json.dumps(doc), encoding="utf8")
        denied = call(source, *preset_options, status=1, diagnostic="migration-preset")
        check(hidden not in str(denied), label)

    hidden = "preset-private-8731"
    for change, label in [
        ({"inherits": "ci"}, "cyclic shared presets"),
        ({"condition": False}, "disabled preset"),
        ({"condition": {"type": "unknown"}}, "unknown condition"),
        ({"condition": {"type": "equals", "lhs": "$penv{HOME}", "rhs": hidden}},
         "no parent environment expansion"),
        ({"toolchainFile": hidden}, "no external toolchain file"),
        ({"generator": "Ninja Multi-Config"}, "ambiguous generator context"),
        ({"environment": {"PRIVATE": hidden}}, "no implicit preset environment"),
        ({"binaryDir": "$env{HOME}/" + hidden}, "no binary location expansion from environment"),
        ({"cacheVariables": {"PASSWORD": hidden}}, "no credentials in presets"),
        ({"cacheVariables": {"CMAKE_PROJECT_INCLUDE": hidden}}, "no startup hook"),
    ]:
        reject(dict(choice, **change), label)
    write(nested, "CMakeUserPresets.json", hidden)
    reject(choice, "private preset include rejected", include=["CMakeUserPresets.json"])
    reject(choice, "preset include cycle", include=["CMakePresets.json"])
    reject(choice, "unsupported preset version", version=999)
    main.write_text('{"version":5,"version":6}', encoding="utf8")
    call(source, *preset_options, status=1, diagnostic="migration-preset")
    main.write_text(json.dumps(dict(selected, include=["../../other.json"])), encoding="utf8")
    call(source, *preset_options, status=1, diagnostic="migration-path")
    check(not (source / "cx.toml").exists(), "unsupported presets cannot modify source manifests")



def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", type=Path, required=True)
    parser.add_argument("--cxc", type=Path)
    parser.add_argument("--work", type=Path, required=True)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--samples", type=Path, help="Save JSON responses in a new directory for offline validation")
    parser.add_argument("--validate", action="store_true", help="Check all responses against the automation schema")
    parser.add_argument("--fmt", type=Path, help="Reviewed fmt 11.1.4 source tree")
    parser.add_argument("--xmake", type=Path, help="Compare two authored fixtures with this Xmake executable")
    parser.add_argument("--generate", action="store_true", help="Also compare CMake-generated Ninja and actual GNU ELF library search")
    selected = parser.add_mutually_exclusive_group()
    selected.add_argument("--presets-only", action="store_true", help="Only run shared configure preset interpretation, rebuild and refresh checks")
    selected.add_argument("--static-only", action="store_true", help="Only run Linux static Ninja search, candidate build and optional GNU references")
    args = parser.parse_args()
    args.work.mkdir(exist_ok=True, parents=True)
    cx = args.cx.resolve(strict=True)
    env = {k: v for k, v in os.environ.items() if not k.startswith("CX_")}
    if args.cxc:
        env["CX_CXC"] = str(args.cxc.resolve(strict=True))
    passed = []
    samples = 0
    static_reference = None
    if args.samples:
        args.samples.mkdir(parents=True, exist_ok=False)
    if args.validate:
        from jsonschema import Draft202012Validator
        schema = json.loads((HERE / "schema/automation.schema.json").read_bytes())
        Draft202012Validator.check_schema(schema)
        validator = Draft202012Validator(schema)

    def check(value, label):
        if not value:
            raise RuntimeError(label)
        passed.append(label)

    def finish():
        result = {"schema": "cx.migration.tests/1", "passed": len(passed), "checks": passed,
                  "includesExternalGraph": args.generate, "includesFmt": bool(args.fmt),
                  "includesXmakeReference": bool(args.xmake), "schemaValidated": args.validate,
                  "presetsOnly": args.presets_only, "staticOnly": args.static_only,
                  "gnuStaticReference": static_reference}
        if args.json:
            args.json.write_text(json.dumps(result, indent=2) + "\n", encoding="utf8")
        print(f"Passed {len(passed)} migration checks")

    with tempfile.TemporaryDirectory(dir=args.work, prefix="CX frontend ") as scratch:
        root = Path(scratch).resolve()
        empty = root / "no tools"
        empty.mkdir()
        env.update(NO_COLOR="1", CX_SDK_STORE=str(root / "store"), CX_TARGET_STORE=str(root / "targets"))

        def call(cwd, *words, status=0, diagnostic=None, build=False):
            nonlocal samples
            # The interpreter and plan validator must not start an upstream tool.
            chosen = env if build else dict(env, PATH=str(empty))
            if not build:
                chosen.pop("CX_CXC", None)
            run = subprocess.run([cx, "migrate", *map(str, words), "--json"], cwd=cwd, env=chosen,
                                 capture_output=True, timeout=360)
            try:
                data = json.loads(run.stdout)
            except ValueError as e:
                raise RuntimeError((words, run.returncode, run.stdout[-600:], run.stderr[-500:])) from e
            if args.samples:
                (args.samples / f"{samples:04}.json").write_bytes(run.stdout)
                samples += 1
            if args.validate:
                problems = list(validator.iter_errors(data))
                if problems:
                    leaf = [p for p in problems[0].context if p.absolute_path]
                    details = [(p.json_path, p.message[:170]) for p in leaf[:10]]
                    raise ValueError((words, str(data)[:220], details))
            if run.returncode != status:
                raise RuntimeError((words, status, run.returncode, str(data)[:1300], run.stderr[-650:]))
            if diagnostic:
                error = data["error"]
                if error["code"] != diagnostic:
                    raise RuntimeError((words, diagnostic, error))
                if diagnostic.startswith("migration-") and diagnostic not in {"migration-blocked"}:
                    loc = data["migration"]["diagnostics"][0]
                    if loc["code"] != diagnostic or min(loc["line"], loc["column"]) < 1:
                        raise RuntimeError(("bad diagnostic", loc))
            return data

        def verify(directory, out, *extra):
            result = call(directory, "verify", out, "--allow-build", "--allow-tests", "-j", 2, *extra, build=True)
            check(result["canStage"] and all(row["build"] == "pass" for row in result["profiles"].values()),
                  out.name + " native build")
            return result

        def run_app(out, name, expected, *extra):
            proc = subprocess.run([cx, "run", "-p", name, *extra], cwd=out, env=env,
                                  capture_output=True, timeout=360)
            if proc.returncode:
                raise RuntimeError((out, name, proc.stderr[-1000:]))
            check(proc.stdout.strip() == expected.encode(), " ".join([out.name, "app", name, *extra]))

        if args.presets_only:
            check_presets(root, args, env, call, verify, run_app, check)
            finish()
            return

        static_reference = check_ninja_static(root, args, env, call, verify, run_app, check)
        if args.static_only:
            finish()
            return

        aurora = root / "aurora"
        shutil.copytree(HERE / "examples/cmake-aurora", aurora, ignore=shutil.ignore_patterns(".cx", "build"))
        before = inventory(aurora)
        a = call(aurora, "cmake")
        check(a["schema"] == "cx.migration.ir/1" and a["mode"] == "source", "typed source graph")
        check(a["version"] == "1.2.0" and a["project"] == "aurora", "project metadata")
        check(a == call(root, "cmake", aurora / "CMakeLists.txt"), "positional entry")
        check(a == call(root, "cmake", aurora, "--file", "CMakeLists.txt"), "relative entry")
        debug, release = targets(a), targets(a, 1)
        check(set(debug) == {"thumb", "image_test", "aurora_image"} == set(release), "CMake matrix")
        check("AURORA_CHECKS=1" in debug["aurora_image"]["config"]["native"]["common"]["defines"],
              "Debug generator expression")
        check(release["aurora_image"]["config"]["native"]["common"]["defines"] == ["NDEBUG"],
              "Release generator expression")
        check("defines" not in debug["thumb"]["config"]["native"]["common"], "no leaked private macro")
        check(debug["thumb"]["config"]["native"]["common"]["includes"] == ["include"], "public includes")
        check(debug["image_test"]["tests"][0]["labels"] == ["image"], "test labels")
        check(debug["thumb"]["uses"][0]["as"] == "aurora::image", "trace target alias")
        check(set(targets(call(aurora, "cmake", "-DBUILD_TESTING=OFF"))) ==
              {"thumb", "aurora_image"}, "cache definition")
        check(set(targets(call(aurora, "cmake", "--target", "aurora::image"))) ==
              {"aurora_image"}, "select an alias")
        private = call(aurora, "cmake", "-DACCESS_TOKEN:STRING=hidden", status=1,
                       diagnostic="migration-private")
        check("hidden" not in str(private), "typed cache definition is redacted")
        hand = call(aurora, "ninja")
        check(set(targets(hand)) == set(debug), "hand-written Ninja roots")
        hand_target = targets(call(aurora, "ninja", "--target", "aurora_image"))
        check(set(hand_target) == {"aurora_image"}, "Ninja alias selects only the archive")
        for name, item in targets(hand).items():
            check(item["linkOrder"] == debug[name]["linkOrder"] and
                  item["config"]["native"]["sources"] == debug[name]["config"]["native"]["sources"],
                  "hand-written Ninja sources and link order for " + name)
        output = root / "direct"
        manifest = call(aurora, "cmake", "--out", output, "--rules", aurora / "migration.toml")
        check(set(manifest["origins"]) == {"thumb", "image_test", "image"}, "TOML mapping")
        check(native(output, "thumb")["link-order"] == ["image"], "mapped link order")
        check(inventory(aurora) == before, "read-only source import")
        call(aurora, "verify", output, status=1, diagnostic="permission")
        r = verify(aurora, output)
        check(all(row["testNames"] == ["edge.alpha"] for row in r["profiles"].values()), "Debug and Release CTest")
        run_app(output, "thumb", "128")
        call(aurora, "apply", output, "--plan", "0" * 64, status=1)
        call(aurora, "apply", output, "--plan", manifest["plan"])
        check((aurora / "cx.toml").is_file(), "stage candidate")
        call(aurora, "rollback", manifest["plan"])
        check(inventory(aurora) == before, "exact CMake rollback")

        x = call(aurora, "xmake")
        check(x["language"] == "xmake" and x["schema"] == a["schema"], "Xmake uses shared IR")
        check(x == call(root, "xmake", aurora / "xmake.lua") ==
              call(root, "xmake", aurora, "--file", "xmake.lua"), "Xmake entry selection")
        check(set(targets(x)) == set(debug) == set(targets(x, 1)), "Xmake matrix")
        for name, item in targets(x).items():
            check(item["linkOrder"] == debug[name]["linkOrder"] and
                  item["config"]["native"]["sources"] == debug[name]["config"]["native"]["sources"],
                  "Xmake and CMake sources and link order for " + name)
        check(set(targets(call(aurora, "xmake", "-DBUILD_TESTING=off"))) ==
              {"thumb", "aurora_image"}, "Xmake boolean option")
        check(set(targets(call(aurora, "xmake", "--target", "thumb"))) ==
              {"thumb", "aurora_image"}, "Xmake selected dependency closure")
        xout = root / "Xmake Aurora"
        xreceipt = call(aurora, "xmake", "--out", xout, "--rules", aurora / "migration.toml")
        check(xreceipt["frontend"] == "xmake" and native(xout, "thumb")["link-order"] == ["image"],
              "Xmake shared TOML mapping")
        check(native(xout, "image_test")["timeout"] == 10, "Xmake milliseconds become seconds")
        v = verify(aurora, xout)
        check(all(row["testNames"] == ["edge.alpha"] for row in v["profiles"].values()),
              "Xmake declared tests verify in both modes")
        run_app(xout, "thumb", "128", "--offline")
        call(aurora, "apply", xout, "--plan", xreceipt["plan"])
        call(aurora, "rollback", xreceipt["plan"])
        check(inventory(aurora) == before, "Xmake exact rollback preserves all three scripts")

        scores = root / "Xmake description"
        xmake_fixture(scores)
        original = inventory(scores)
        if args.xmake:
            exe = args.xmake.resolve(strict=True)
            reference_xmake(exe, aurora, root, env, {"debug": "128", "release": "128"}, "thumb", check)
            reference_xmake(exe, scores, root, env, {"debug": "33", "release": "34"}, "scores", check)
        score_ir = call(scores, "xmake")
        check(score_ir["project"] == "scores" and score_ir["version"] == "2.7.4", "Xmake metadata")
        tree = targets(score_ir)
        check(set(tree) == {"scores", "base", "left", "right"}, "Xmake closures and include scopes")
        check(tree["scores"]["linkOrder"] == ["left", "right", "base"], "Xmake diamond order")
        check(tree["base"]["origin"]["file"] == "packages/core/xmake.lua", "Xmake included origins")
        check(tree["base"]["config"]["native"]["sources"] ==
              ["packages/core/src/nested/base.cpp", "packages/core/src/number.c"],
              "Xmake recursive glob, two exclusions and remove_files")
        check(tree["base"]["config"]["native"]["cStandard"] == 11 and
              tree["left"]["config"]["cpp"] == 20, "Xmake language standards")
        macros = tree["scores"]["config"]["native"]["common"]["defines"]
        check({"PUBLIC_BASE", "API_VERSION=1", "USE_TRACE=1", "VALUE1=2", "VALUE2=4"} <= set(macros)
              and "PRIVATE_BASE" not in macros, "Xmake public, interface and local definitions")
        off = call(scores, "xmake", "-Dtrace=false", "--config", "debug")
        check(len(off["builds"][0]["configs"]) == 1 and
              "USE_TRACE=1" not in targets(off)["scores"]["config"]["native"]["common"]["defines"],
              "Xmake option scope and profile filter")
        cout = root / "Xmake scores"
        scores_receipt = call(scores, "xmake", "--out", cout)
        check(inventory(scores) == original, "Xmake evaluation leaves source checkout untouched")
        check(set(scores_receipt["generated"]) ==
              {"cx-generated/Debug/cfg/score.h", "cx-generated/Release/cfg/score.h"},
              "Xmake configuration templates are isolated by mode")
        check((cout / "packages/core/empty").is_dir(), "standalone candidate keeps empty include paths")
        native_scores = native(cout, "scores")
        check(native_scores["sources"] == ["main.cpp", "dev.cpp"] and
              native_scores["sources-release"] == ["main.cpp", "release.c"],
              "Xmake Debug and Release replace a translation unit")
        verify(scores, cout)
        run_app(cout, "scores", "33", "--offline")
        run_app(cout, "scores", "34", "--offline", "--release")
        write(scores, "packages/core/src/nested/extra.cpp", "int extra() { return 4; }\n")
        changed = call(scores, "diff", cout, status=1)["changed"]
        check(any(s.startswith("glob/packages/core/src/**.cpp") for s in changed), "Xmake glob drift")
        fresh = root / "scores refreshed"
        refreshed_scores = call(scores, "refresh", cout, "--out", fresh)
        check("packages/core/src/nested/extra.cpp" in native(fresh, "base")["sources"]
              and refreshed_scores["plan"] != scores_receipt["plan"], "Xmake refresh re-evaluates Lua")

        # One task dispatches several binary targets. Its code is inspected
        # as literal syntax, with no imports or Lua VM active during migration.
        tasks = root / "explicit run task"
        write(tasks, "lib.c", "int original(void) { return 42; }\n")
        write(tasks, "test.c", "int original(void);\nint main(void) { return original() != 42; }\n")
        template = """set_project("tasks")
target("localapi")
    set_kind("$(kind)")
    add_files("lib.c")
target("probe")
    set_kind("binary")
    set_default(false)
    add_deps("localapi")
    add_links("localapi")
    add_linkdirs("$(builddir)")
    add_files("test.c")
task("check")
    on_run(function ()
        import("core.project.task")
        task.run("run", {target="probe"})
    end)
    set_menu {usage = "xmake check", description = "Run", options = {}}
"""
        write(tasks, "xmake.lua", template)
        check(set(targets(call(tasks, "xmake"))) == {"localapi"}, "run task requires selection")
        settings = ["--config", "Debug", "--target", "check"]
        task_graph = targets(call(tasks, "xmake", *settings))
        probe = task_graph["probe"]
        check(task_graph["localapi"]["config"]["native"]["kind"] == "static" and
              probe["linkOrder"] == ["localapi"] and
              probe["tests"][0]["name"] == "check.probe" and
              probe["tests"][0]["origin"]["line"] == 15, "literal run task with local linkage")
        converted = root / "Xmake task workspace"
        call(tasks, "xmake", *settings, "--out", converted)
        verify(tasks, converted)
        replay = root / "Xmake task refreshed"
        call(tasks, "refresh", converted, "--out", replay)
        check(native(replay, "probe")["label"] == "check.probe", "refresh preserves task selection")
        for old, new, code in [
            ('"core.project.task"', '"plugin.native"', "task"),
            ('task.run("run", {target="probe"})', 'os.exec("touch unexpected")', "task"),
            ('{target="probe"}', '{target="probe", program="shell"}', "task"),
            ('{target="probe"}', '{target="localapi"}', "task"),
            ('{target="probe"}', '{target=choose()}', "task"),
            ('options = {}', 'options = {{"x", "debug"}}', "task"),
            ('add_links("localapi")', 'add_links("unrelated")', "link"),
            ('add_files("lib.c")', 'add_files("lib.c")\n    set_filename("renamed.a")', "link"),
            ('add_linkdirs("$(builddir)")', 'add_linkdirs("../unsafe")', "link"),
        ]:
            write(tasks, "xmake.lua", template.replace(old, new))
            call(tasks, "xmake", *settings, status=1, diagnostic="migration-" + code)
            check(not (tasks / "unexpected").exists(), "refused task script or external link directory")

        spec = root / "scopes"
        write(spec, "CMakeLists.txt", r'''
cmake_minimum_required(VERSION 3.24)
project(projects VERSION 1.2 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_C_EXTENSIONS OFF)
include(CTest)
include(cmake/vars.cmake)
include(cmake/vars.cmake)
option(PRETEND "Extra option" OFF)
if(FALSE)
  execute_process(COMMAND unreachable)
elseif(DEFINED VERIFY AND (VERIFY STREQUAL "yes" OR PRETEND))
  set(RESULT 42)
else()
  message(FATAL_ERROR "missing cache entry")
endif()
configure_file(options.h.in include/options.h @ONLY)
add_subdirectory(lib)
add_executable(ui main.cpp)
target_link_libraries(ui PRIVATE lib::bridge)
target_include_directories(ui PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/include")
target_compile_definitions(ui PRIVATE CHECK=$<IF:$<CONFIG:Debug>,1,0>)
add_executable(probe probe.cpp)
add_test(NAME first COMMAND probe 1)
add_test(NAME second COMMAND $<TARGET_FILE:probe> 2)
set_tests_properties(first second PROPERTIES TIMEOUT 15)
''')
        write(spec, "cmake/vars.cmake", r'''
include_guard(GLOBAL)
#[=[ disabled
execute_process(COMMAND ignored)
]=]
function(bump n)
  math(EXPR count "(${n} + 3) * 2")
  set(ANSWER ${count} PARENT_SCOPE)
endfunction()
bump(18)
macro(add_includes name)
  target_include_directories(${name} INTERFACE "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>")
endmacro()
''')
        write(spec, "options.h.in", "#cmakedefine01 PRETEND\n#define ANSWER @ANSWER@\n#define RESULT @RESULT@\n")
        write(spec, "lib/CMakeLists.txt", r'''
set(CMAKE_DEBUG_POSTFIX "_debug")
add_library(api INTERFACE)
add_includes(api)
target_compile_definitions(api INTERFACE API=1)
file(GLOB files CONFIGURE_DEPENDS RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" "*.c" "*.cpp")
add_library(bridge STATIC ${files})
add_library(lib::bridge ALIAS bridge)
target_link_libraries(bridge PUBLIC api)
set_source_files_properties(core.c PROPERTIES COMPILE_DEFINITIONS "N=40")
target_compile_definitions(bridge PRIVATE $<$<COMPILE_LANGUAGE:C>:BRIDGE_C> $<$<COMPILE_LANGUAGE:CXX>:BRIDGE_CPP>)
''')
        write(spec, "lib/include/contract.h", "#pragma once\nextern \"C\" int core(void);\nint answer();\n")
        write(spec, "lib/core.c", r'''
#if !defined(BRIDGE_C) || defined(BRIDGE_CPP) || __STDC_VERSION__ != 201112L
#error C configuration
#endif
int core(void) { return API+N; }
''')
        write(spec, "lib/answer.cpp", r'''
#include "contract.h"
#if defined(BRIDGE_C) || !defined(BRIDGE_CPP) || __cplusplus != 202002L
#error CXX configuration
#endif
int answer() { return core()+API; }
''')
        write(spec, "main.cpp", r'''
#include <contract.h>
#include <options.h>
#include <cstdio>
#if defined(BRIDGE_CPP) || defined(BRIDGE_C) || !defined(API) || PRETEND
#error leaked compile definition
#endif
#ifdef NDEBUG
static_assert(CHECK==0);
#else
static_assert(CHECK==1);
#endif
int main() { std::printf("%d\n", answer()); return !(ANSWER == RESULT && RESULT == answer()); }
''')
        write(spec, "probe.cpp", """
int main(int argc,char** argv) { return !(argc==2&&(argv[1][0]=='1'||argv[1][0]=='2')); }
""")
        scope_out = root / "mixed"
        initial = inventory(spec)
        s = call(spec, "cmake", "--out", scope_out, "-DVERIFY:STRING=yes")
        check(inventory(spec) == initial, "no configure writes in source")
        check(s["version"] == "1.2.0", "partial version")
        check(s["generated"].keys() == {"cx-generated/include/options.h"}, "configured header")
        check(native(scope_out, "bridge")["c-standard"] == 11, "preserve C standard")
        check(native(scope_out, "bridge")["output-dev"] != native(scope_out, "bridge")["output-release"],
              "profile output names")
        first_run = verify(spec, scope_out)
        check(all(v["testNames"] == ["first", "second"] for v in first_run["profiles"].values()), "multiple tests per executable")
        run_app(scope_out, "ui", "42")
        call(spec, "apply", scope_out, "--plan", s["plan"])
        check((spec / "cx-generated/include/options.h").is_file(), "apply generated file")
        call(spec, "rollback", s["plan"])
        check(inventory(spec) == initial, "generated header rollback")
        write(spec, "lib/extra.cpp", "int extra(){return 1;}\n")
        changes = call(spec, "diff", scope_out, status=1)
        check(any(n.startswith("glob/") for n in changes["changed"]), "new glob input detected")
        with (spec / "cmake/vars.cmake").open("a") as stream:
            stream.write("# altered include\n")
        changes = call(spec, "diff", scope_out, status=1)
        check("source/cmake/vars.cmake" in changes["changed"], "include edit detected")
        refreshed = root / "regenerated"
        again = call(spec, "refresh", scope_out, "--out", refreshed)
        check("lib/extra.cpp" in again["inputs"] and again["defines"] == s["defines"], "source refresh with cache replay")
        verify(spec, refreshed)

        staged = root / "configured input"
        stage_out = root / "configured output"
        write(staged, "CMakeLists.txt", r'''
cmake_minimum_required(VERSION 3.21)
project(segments VERSION 1.2.3 LANGUAGES CXX)
include(CheckTypeSize)
check_type_size(size_t SIZE_T)
get_property(multi GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(multi OR NOT HAVE_SIZE_T)
    message(FATAL_ERROR "unexpected context")
endif()
file(READ original.txt first LIMIT 3)
file(READ original.txt last OFFSET 5 LIMIT 2)
file(READ original.txt tail OFFSET 999 LIMIT 2)
file(READ bytes.bin raw HEX OFFSET 1 LIMIT 2)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/cfg.in" "unused")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/cfg.in" "//${first}")
file(APPEND "${CMAKE_CURRENT_BINARY_DIR}/cfg.in" "//${last}" "${tail}")
file(APPEND "${CMAKE_CURRENT_BINARY_DIR}/cfg.in" "#define N @SIZE_T@\n#define TOKEN 0x@raw@\n")
configure_file("${CMAKE_CURRENT_BINARY_DIR}/cfg.in" config.h @ONLY)
if(NOT EXISTS "${CMAKE_CURRENT_BINARY_DIR}/config.h")
  message(FATAL_ERROR "generated input not visible")
endif()
add_executable(segments main.cpp)
target_include_directories(segments PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
''')
        (staged / "original.txt").write_bytes(b"abcd\nwxyz\n")
        (staged / "bytes.bin").write_bytes(b"\0\xff\x81\0")
        write(staged, "main.cpp", '#include "config.h"\nstatic_assert(N==8 && TOKEN==0xff81);\nint main(){}\n')
        prior = inventory(staged)
        call(staged, "cmake", status=1, diagnostic="migration-probe")
        receipt = call(staged, "cmake", "-DSIZE_T=8", "--out", stage_out)
        header = b"//abc\n//wx\n#define N 8\n#define TOKEN 0xff81\n".replace(b"\n", os.linesep.encode())
        check(receipt["generated"]["cx-generated/config.h"] == hashlib.sha256(header).hexdigest(),
              "partial reads and append preserve virtual files in both profiles")
        check(receipt["sourceInputs"]["bytes.bin"] == prior["bytes.bin"], "hex read hashes the entire input")
        check("main.cpp" in receipt["inputs"] and "bytes.bin" not in receipt["inputs"],
              "configuration inputs stay out of the compilation set")
        check(inventory(staged) == prior, "virtual writes leave source untouched")
        verify(staged, stage_out)
        original_prefix, ported_prefix = root / "original-files", root / "ported-files"
        for directory in (original_prefix, ported_prefix):
            (directory / "include").mkdir(parents=True)
        (original_prefix / "include/config.h").write_bytes(header)
        shutil.copyfile(stage_out / "cx-generated/config.h", ported_prefix / "include/config.h")
        audit_install = ("install-check", stage_out, "--config", "Release",
                         "--reference-prefix", original_prefix, "--candidate-prefix", ported_prefix)
        compared = call(staged, *audit_install)
        check(compared["status"] == "match" and compared["categories"] == {"header": {"identical": 1}}
              and not compared["installationVerified"] and not compared["abiVerified"],
              "independent generated header stage comparison preserves verification boundaries")
        (ported_prefix / "include/config.h").unlink()
        absent = call(staged, *audit_install, status=1)
        check(absent["status"] == "different" and absent["counts"]["missing"] == 1 and
              absent["files"][0]["path"] == "include/config.h", "detect a missing installed header")
        (staged / "bytes.bin").write_bytes(b"\0\xff\x81\x01")
        changed = call(staged, "diff", stage_out, status=1)
        check("source/bytes.bin" in changed["changed"], "unread bytes invalidate a slice input")
        with (staged / "CMakeLists.txt").open("a") as stream:
            stream.write('file(APPEND "${CMAKE_CURRENT_BINARY_DIR}/cfg.in" "${CMAKE_BUILD_TYPE}")\n')
        varied = call(staged, "cmake", "-DSIZE_T=8")
        check(len(varied["generated"]) == 4 and
              varied["generated"]["cx-generated/Debug/cfg.in"] !=
              varied["generated"]["cx-generated/Release/cfg.in"],
              "profile-specific virtual binary trees")
        chosen = call(staged, "cmake", "-DSIZE_T=8", "--config", "Release")
        check(len(chosen["builds"][0]["configs"]) == 1, "explicit profile resolves generated differences")

        matrix = root / "matrix project"
        matrix_out = root / "profiled"
        write(matrix, "CMakeLists.txt", r'''
cmake_minimum_required(VERSION 3.21)
project(matrix LANGUAGES C CXX)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_EXTENSIONS OFF)
configure_file(version.h.in cfg/version.h @ONLY)
configure_file(label.cpp.in cfg/label.cpp @ONLY)
add_executable(layout main.cpp "${CMAKE_CURRENT_BINARY_DIR}/cfg/label.cpp"
    "$<$<CONFIG:Debug>:dev.cpp>" "$<$<CONFIG:Release>:prod.c>")
set_source_files_properties(dev.cpp PROPERTIES COMPILE_DEFINITIONS N=17)
set_source_files_properties(prod.c PROPERTIES COMPILE_DEFINITIONS N=23)
target_include_directories(layout SYSTEM PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/cfg")
''')
        write(matrix, "version.h.in", '#define TAG "@CMAKE_BUILD_TYPE@"\n')
        write(matrix, "label.cpp.in", '#include "version.h"\nconst char* label(){return TAG;}\n// @CMAKE_BUILD_TYPE@\n')
        write(matrix, "main.cpp", r'''
#include <version.h>
#include <cstdio>
extern "C" int value();
const char* label();
int main(){std::printf("%s/%s/%d\n", TAG, label(), value());}
''')
        write(matrix, "dev.cpp", 'extern "C" int value() {return N;}\n')
        write(matrix, "prod.c", '_Static_assert(__STDC_VERSION__ == 201112L, "C11"); int value(void){return N;}\n')
        before_matrix = inventory(matrix)
        receipt = call(matrix, "cmake", "--out", matrix_out)
        cfg = native(matrix_out, "layout")
        check(cfg["sources"] == ["main.cpp", "cx-generated/Debug/cfg/label.cpp", "dev.cpp"] and
              cfg["sources-release"] == ["main.cpp", "cx-generated/Release/cfg/label.cpp", "prod.c"],
              "independent source sequences for Debug and Release")
        check("prod.c" in receipt["inputs"] and "dev.cpp" in receipt["inputs"] and
              "prod.c" in cfg["per-file-release"] and "dev.cpp" in cfg["per-file-dev"],
              "profile-specific input receipt and compiler options")
        for profile, args_, key in [("dev", [], "sources"), ("release", ["--release"], "sources-release")]:
            preview = json.loads(subprocess.run(
                [cx, "project", "plan", "--json", *args_], cwd=matrix_out, env=env,
                capture_output=True, timeout=60, check=True).stdout)
            check(preview["profile"] == profile and
                  [item["file"] for item in preview["inputs"] if item["kind"] == "source"] == cfg[key],
                  "planned source order for " + profile)
        verify(matrix, matrix_out)
        run_app(matrix_out, "layout", "Debug/Debug/17")
        run_app(matrix_out, "layout", "Release/Release/23", "--release")
        run_app(matrix_out, "layout", "Debug/Debug/17", "--offline")
        call(matrix, "apply", matrix_out, "--plan", receipt["plan"])
        run_app(matrix, "layout", "Release/Release/23", "--release")
        call(matrix, "rollback", receipt["plan"])
        # Native builds may have created their own lock during the staged run.
        if (matrix / "cx.lock").is_file():
            (matrix / "cx.lock").unlink()
        check(inventory(matrix) == before_matrix, "profiled rollback restores original contents")
        write(matrix, "prod.c", "int value(void){return 42;}\n")
        check("source/prod.c" in call(matrix, "diff", matrix_out, status=1)["changed"],
              "a release-only input invalidates the migration plan")
        call(matrix, "cmake", "--config", "Debug", "-DCMAKE_BUILD_TYPE=Release",
             status=1, diagnostic="migration-config")

        check_presets(root, args, env, call, verify, run_app, check)

        # A nested CMake entry controls CMake's source directory. Input
        # access is still limited to the explicitly selected source tree.
        nested = root / "Nested source"
        entry = "tools/cmake/CMakeLists.txt"
        where = "tools/cmake"
        write(nested, "CMakeLists.txt", 'message(FATAL_ERROR "wrong entry")\n')
        write(nested, where + "/config/where.cmake", r"""
if(NOT CMAKE_CURRENT_LIST_DIR STREQUAL "${CMAKE_SOURCE_DIR}/config")
  message(FATAL_ERROR "include directory mismatch")
endif()
if(NOT CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
  message(FATAL_ERROR "include changed the source directory")
endif()
""")
        write(nested, where + "/inside/CMakeLists.txt", r"""
if(NOT CMAKE_CURRENT_BINARY_DIR STREQUAL "${CMAKE_BINARY_DIR}/inside")
  message(FATAL_ERROR "absolute child source did not map below the current binary directory")
endif()
if(NOT PROJECT_IS_TOP_LEVEL OR NOT PROJECT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
  message(FATAL_ERROR "directory without a project lost the parent project")
endif()
add_library(inside STATIC part.c)
""")
        write(nested, where + "/inside/part.c", "int inside(void) {return 30;}\n")
        write(nested, "outside/CMakeLists.txt", r"""
project(Component VERSION 3.8 LANGUAGES C)
get_directory_property(parent PARENT_DIRECTORY)
if(PROJECT_IS_TOP_LEVEL OR Component_IS_TOP_LEVEL OR NOT Embedding_IS_TOP_LEVEL)
  message(FATAL_ERROR "child claims top-level project")
endif()
if(NOT parent STREQUAL CMAKE_SOURCE_DIR OR NOT CMAKE_PROJECT_NAME STREQUAL "Embedding")
  message(FATAL_ERROR "parent project mismatch")
endif()
if(NOT PROJECT_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR OR
   NOT Component_BINARY_DIR STREQUAL "${CMAKE_BINARY_DIR}/deps/component")
  message(FATAL_ERROR "project directories mismatch")
endif()
if(NOT CMAKE_PROJECT_VERSION STREQUAL "1.2.3.4" OR NOT PROJECT_VERSION STREQUAL "3.8")
  message(FATAL_ERROR "nested project versions leaked")
endif()
configure_file(config.h.in include/config.h @ONLY)
add_library(outside STATIC part.c)
target_include_directories(outside PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/include")
""")
        write(nested, "outside/config.h.in", "#define ANSWER (@PROJECT_VERSION_MINOR@ + @Embedding_VERSION_TWEAK@)\n")
        write(nested, "outside/part.c", '#include "config.h"\nint outside(void) {return ANSWER;}\n')
        write(nested, "extra/CMakeLists.txt", "message(FATAL_ERROR \"conflicting binary tree reached\")\n")
        write(nested, "app.c", r"""#include <stdio.h>
int inside(void);
int outside(void);
int main(void) { printf("%d\n", inside() + outside()); return 0; }
""")
        template = r"""cmake_minimum_required(VERSION 3.21)
project(Embedding VERSION 1.2.3.4 DESCRIPTION "A nested project" HOMEPAGE_URL "https://example.invalid" LANGUAGES C)
if(NOT PROJECT_IS_TOP_LEVEL OR NOT Embedding_IS_TOP_LEVEL OR
   NOT CMAKE_CURRENT_LIST_DIR STREQUAL CMAKE_SOURCE_DIR OR
   NOT PROJECT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR OR
   NOT Embedding_BINARY_DIR STREQUAL CMAKE_BINARY_DIR)
  message(FATAL_ERROR "entry project directory mismatch")
endif()
if(NOT CMAKE_PROJECT_DESCRIPTION STREQUAL "A nested project" OR
   NOT CMAKE_PROJECT_HOMEPAGE_URL STREQUAL "https://example.invalid")
  message(FATAL_ERROR "top-level project metadata mismatch")
endif()
include(config/where.cmake)
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/inside/")
add_subdirectory(../../outside deps/component)
add_executable(tool ../../app.c)
target_link_libraries(tool PRIVATE outside inside)
"""
        script = write(nested, entry, template)
        snapshot = inventory(nested)
        options = ("cmake", "--file", entry, "--config", "Release")
        info = call(nested, *options)
        check(info["project"] == "Embedding" and info["version"] == "1.2.3" and
              any("fourth version" in note for note in info["notes"]),
              "entry project metadata and explicit four-part version note")
        check(set(targets(info)) == {"inside", "outside", "tool"} and
              targets(info)["tool"]["linkOrder"] == ["outside", "inside"],
              "nested directory target graph")
        check(info["entry"] == entry and entry in info["inputs"] and
              "CMakeLists.txt" not in info["inputs"] and "outside/CMakeLists.txt" in info["inputs"] and
              "outside/part.c" in targets(info)["outside"]["config"]["native"]["sources"],
              "paths relative to declared input boundary")
        converted = root / "Nested candidate"
        receipt = call(nested, *options, "--out", converted)
        generated = "cx-generated/deps/component/include/config.h"
        check((converted / generated).read_text(encoding="utf8") == "#define ANSWER (8 + 4)\n" and
              inventory(nested) == snapshot, "child generated header is isolated and source is unchanged")
        verify(nested, converted)
        run_app(converted, "tool", "42", "--release")
        if args.generate:
            reference = root / "Nested reference"
            proc = subprocess.run(["cmake", "-S", nested / where, "-B", reference, "-G", "Ninja",
                                   "-DCMAKE_BUILD_TYPE=Release"], cwd=nested, env=env,
                                  capture_output=True, timeout=300)
            if proc.returncode:
                raise RuntimeError((proc.stdout[-620:], proc.stderr[-600:]))
            verified = verify(nested, converted, "--from-build", reference)
            check(verified["profiles"]["Release"]["baseline"] == "built" and
                  (reference / "deps/component/include/config.h").read_bytes() ==
                  (converted / generated).read_bytes(), "real nested CMake baseline and header bytes")
        wrong = root / "Wrong baseline"
        cache = "CMAKE_HOME_DIRECTORY:INTERNAL="
        write(wrong, "CMakeCache.txt", "// " + cache + (nested / where).as_posix() + "\n" +
              cache + nested.as_posix() + "\nCMAKE_BUILD_TYPE:STRING=Debug\n")
        denied = call(nested, "verify", converted, "--allow-build", "-j", "1", "--from-build",
                      wrong, build=True, status=1, diagnostic="migration")
        check("source root" in denied["error"]["message"], "repository root cannot replace the entry directory")
        write(wrong, "CMakeCache.txt", (cache + (nested / where).as_posix() + "\n") * 2)
        denied = call(nested, "verify", converted, "--allow-build", "-j", "1", "--from-build",
                      wrong, build=True, status=1, diagnostic="migration")
        check("ambiguous" in denied["error"]["message"], "reject duplicate baseline directories")
        write(wrong, "CMakeCache.txt", cache + (nested / where).as_posix() +
              "\n// CMAKE_BUILD_TYPE:STRING=Release\nCMAKE_CONFIGURATION_TYPES:STRING=Debug;MinSizeRel\n")
        denied = call(nested, "verify", converted, "--allow-build", "-j", "1", "--from-build",
                      wrong, build=True, status=1, diagnostic="migration")
        check("no baseline for Release" in denied["error"]["message"], "require exact configuration")
        call(nested, "apply", converted, "--plan", receipt["plan"], status=1, diagnostic="migration")
        check(not (nested / "cx.toml").exists(), "a failed baseline check revokes earlier approval")
        fresh = root / "Nested refresh"
        refreshed = call(nested, "refresh", converted, "--out", fresh)
        check(refreshed["entry"] == entry and refreshed["plan"] == receipt["plan"],
              "refresh retains a nested entry")
        call(root, "cmake", nested / entry, "--config", "Release", status=1,
             diagnostic="migration-path")
        check(inventory(nested) == snapshot, "a positional file cannot grant access to ancestors")
        original = "add_subdirectory(../../outside deps/component)"
        for replacement, diagnosis in [
            ("add_subdirectory(../../outside)", "path"),
            ("add_subdirectory(../../outside ../escape)", "path"),
            ("add_subdirectory(../../outside .)", "duplicate"),
            (original + "\nadd_subdirectory(../../extra deps/a/../component)", "duplicate"),
            ("add_subdirectory(../../../external deps/component)", "path"),
        ]:
            script.write_text(template.replace(original, replacement), encoding="utf8")
            denied = call(nested, *options, status=1, diagnostic="migration-" + diagnosis)
            check(denied["diagnostics"][0]["file"] == entry, "nested path guard " + replacement)
        script.write_text(template, encoding="utf8")
        if os.name != "nt":
            linked = nested / "cx-generated/deps"
            linked.parent.mkdir()
            linked.symlink_to(nested / "extra", target_is_directory=True)
            call(nested, *options, status=1, diagnostic="migration-path")
            check(not (nested / "extra/component").exists(), "reject a linked binary directory")

        # A CMake diamond with direct, repeated and transitive libraries.
        # The probe is an explicit answer. The frontend runs no compiler.
        order = root / "CMake order"
        prefix = "C:/cx-toolchain" if os.name == "nt" else "/opt/cx-toolchain"
        write(order, "packages/core/CMakeLists.txt", r"""
function(check_parent)
  get_directory_property(outer PARENT_DIRECTORY)
  get_directory_property(folder SOURCE_DIR)
  get_property(binary DIRECTORY PROPERTY BINARY_DIR)
  if(NOT outer STREQUAL CMAKE_SOURCE_DIR OR NOT folder STREQUAL CMAKE_CURRENT_SOURCE_DIR OR NOT binary STREQUAL CMAKE_CURRENT_BINARY_DIR)
    message(FATAL_ERROR "Wrong directory scope")
  endif()
endfunction()
check_parent()
add_library(core STATIC core.c)
target_compile_definitions(core INTERFACE CORE_VALUE=21)
target_link_libraries(core PUBLIC m)
""")
        write(order, "packages/core/core.c", "int value(void) { return 21; }\n")
        for name in ("first", "second"):
            write(order, name + ".c", "#if CORE_VALUE != 21\n#error bad usage\n#endif\n"
                  "int value(void);\nint " + name + "(void) { return value(); }\n")
        write(order, "bundle.c", "#if SECOND_USAGE != 17\n#error missing usage\n#endif\n"
              "int bundle(void) {return 0;}\n")
        write(order, "main.c", r"""#include <stdio.h>
#if defined(BUNDLE_CLIENT) && defined(SECOND_USAGE)
#error private compile settings leaked
#endif
int first(void);
int second(void);
int main(void) {printf("%d\n", first() + second());}
""")
        template = r"""cmake_minimum_required(VERSION 3.15)
project(order VERSION 1.1.0 LANGUAGES C)
include(CheckFunctionExists)
check_function_exists(log2 HAS_MATH)
if(NOT HAS_MATH)
  message(FATAL_ERROR "need a reviewed math library")
endif()
get_directory_property(parent PARENT_DIRECTORY)
if(parent)
  message(FATAL_ERROR "unexpected top-level parent")
endif()
include(GNUInstallDirs)
get_filename_component(where "${CMAKE_INSTALL_FULL_LIBDIR}" ABSOLUTE)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/order.pc" "${where}|${CMAKE_INSTALL_FULL_INCLUDEDIR}")
add_subdirectory(packages/core)
foreach(name first second)
  add_library(${name} STATIC ${name}.c)
endforeach()
target_link_libraries(first PRIVATE core)
target_link_libraries(second PUBLIC core)
target_compile_definitions(second INTERFACE SECOND_USAGE=17)
add_library(bundle STATIC bundle.c)
target_link_libraries(bundle PUBLIC first PRIVATE second PUBLIC core)
add_executable(outer main.c)
target_compile_definitions(outer PRIVATE BUNDLE_CLIENT=1)
target_link_libraries(outer PRIVATE bundle)
add_executable(combine main.c)
target_link_libraries(combine PRIVATE first second core m)
add_executable(repeated main.c)
target_link_libraries(repeated PRIVATE core first second)
add_executable(indirect main.c)
target_link_libraries(indirect PRIVATE first second)
"""
        script = write(order, "CMakeLists.txt", template)
        blocked = call(order, "cmake", status=1, diagnostic="migration-probe")
        check("-DHAS_MATH" in blocked["error"]["message"], "check_function_exists is explicit")
        options = ["--config", "Release", "-DHAS_MATH=ON", "-DCMAKE_INSTALL_PREFIX=" + prefix,
                   "-DCMAKE_INSTALL_LIBDIR=lib64"]
        graph = targets(call(order, "cmake", *options))
        expected_orders = dict(combine=["first", "second", "core"],
                               repeated=["core", "first", "second", "core"],
                               indirect=["first", "second", "core"],
                               outer=["bundle", "first", "second", "core"])
        for app, expected in expected_orders.items():
            cfg = graph[app]["config"]["native"]
            check(graph[app]["linkOrder"] == expected and cfg["link"] == ["-lm"] and
                  cfg["common"]["defines"].count("CORE_VALUE=21") == 1,
                  app + " local archive order, common usage and math library")
        folder = root / "CMake ordered workspace"
        call(order, "cmake", *options, "--out", folder)
        check((folder / "cx-generated/order.pc").read_text("utf8") ==
              prefix + "/lib64|" + prefix + "/include", "lexical install paths and child scopes")
        verify(order, folder)
        command = [cx, "build", "--workspace", "--offline", "--release", "-j", "1", "--json"]
        result = subprocess.run(command, cwd=folder, env=env, capture_output=True, timeout=360)
        if result.returncode:
            raise RuntimeError(("native link comparison", result.stdout[-450:], result.stderr[-350:]))
        emitted = json.loads(result.stdout)
        details = emitted["linkDetails"]
        if args.validate:
            validator.evolve(schema=schema["$defs"]["linkResults"]).validate(details)
        by_path = {Path(value): key for key, value in emitted["outputs"].items()}
        for app, expected in expected_orders.items():
            actual = [by_path.get(Path(arg), arg) for arg in emitted["links"][app]
                      if Path(arg) in by_path or arg == "-lm"]
            check(actual == [*expected, "-lm"] and details[app]["orderedLibraries"] == expected and
                  set(details[app]["libraries"]) == set(expected), app + " actual native linker order")
            run_app(folder, app, "42", "--offline", "--release")
        check(all(details[name]["orderedLibraries"] == [] for name in ("first", "second", "core", "bundle")),
              "archive actions have no library operands")
        for old, new, code in [
            ("PRIVATE first second core m", "PRIVATE first m second core", "link"),
            ("PARENT_DIRECTORY", "UNKNOWN_PROPERTY", "property"),
            ("ABSOLUTE)", "REALPATH)", "path"),
        ]:
            script.write_text(template.replace(old, new), encoding="utf8")
            denied = call(order, "cmake", *options, status=1, diagnostic="migration-" + code)
            check(denied["diagnostics"][0]["file"] == "CMakeLists.txt", "reject " + new)
        script.write_text(template, encoding="utf8")
        call(order, "cmake", *options, "-DCMAKE_LINK_LIBRARIES_STRATEGY=REORDER_FREELY",
             status=1, diagnostic="migration-link")

        # Host text output, explicit styles and byte-preserving copies.
        lines = root / "CMake line endings"
        source = write(lines, "template.in", "")
        source.write_bytes(b"#define VALUE @N@\r\n#define NEXT 1")
        binary = lines / "blob.dat"
        binary.write_bytes(b"\x00\xff\n\r\n\x81\x00")
        write(lines, "main.c", '#include "native.h"\nint main(void) {return VALUE + NEXT != 42;}\n')
        template = r"""cmake_minimum_required(VERSION 3.15)
project(endings C)
set(N 41)
configure_file(template.in native.h @ONLY)
configure_file(template.in unix.h @ONLY NEWLINE_STYLE LF)
configure_file(template.in dos.h NEWLINE_STYLE WIN32 @ONLY)
configure_file(blob.dat copy.dat COPYONLY)
file(READ "${CMAKE_CURRENT_BINARY_DIR}/copy.dat" copied HEX)
if(NOT copied STREQUAL "00ff0a0d0a8100")
  message(FATAL_ERROR "byte copy changed")
endif()
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/joined.txt" "first\n")
file(APPEND "${CMAKE_CURRENT_BINARY_DIR}/joined.txt" "second\n")
file(STRINGS "${CMAKE_CURRENT_BINARY_DIR}/joined.txt" second REGEX "^second$")
if(NOT second STREQUAL "second")
  message(FATAL_ERROR "line matching failed")
endif()
configure_file("${CMAKE_CURRENT_BINARY_DIR}/joined.txt" normalized.txt NEWLINE_STYLE UNIX)
add_executable(endings main.c)
target_include_directories(endings PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
"""
        script = write(lines, "CMakeLists.txt", template)
        out = root / "Line ending outputs"
        call(lines, "cmake", "--config", "Release", "--out", out)
        lf = b"#define VALUE 41\n#define NEXT 1\n"
        sep = os.linesep.encode("ascii")
        expected = {"native.h": lf.replace(b"\n", sep), "dos.h": lf.replace(b"\n", b"\r\n"),
                    "unix.h": lf, "copy.dat": binary.read_bytes(), "normalized.txt": b"first\nsecond\n",
                    "joined.txt": b"first" + sep + b"second" + sep}
        for name, data in expected.items():
            check((out / "cx-generated" / name).read_bytes() == data, name + " exact generated bytes")
        verify(lines, out)
        binary.write_bytes(b"changed")
        check("source/blob.dat" in call(lines, "diff", out, status=1)["changed"], "binary copy drift")
        script.write_text(template.replace("COPYONLY", "COPYONLY NEWLINE_STYLE LF"), encoding="utf8")
        call(lines, "cmake", status=1, diagnostic="migration-syntax")

        # A local archive passed through -L/-l and a pinned, static byte-string
        # transform. Only the candidate compiler runs. Never run the driver.
        embed = root / "Ninja bytes"
        driver = write(embed, "scripts/emit.sh", "touch unexpected\n")
        payload = embed / "raw.bin"
        payload.write_bytes(bytes([0, 255, 13, 10]) + b"thirteenbytes")
        write(embed, "value.cc", """#include "build/data.h"
int value() {
    return sizeof(kInput) == 18 && kInput[0] == 0 && (unsigned char)kInput[1] == 255 &&
           kInput[2] == 13 && kInput[3] == 10 && kInput[16] == 's' ? 42 : -1;
}
""")
        write(embed, "probe.cc", r"""#include <cstdio>
int value();
int main(){std::printf("%d\n", value());}
""")
        template = """rule bytes
  command = ./scripts/emit.sh kInput < $in > $out
rule compile
  command = c++ -std=c++11 -fdiagnostics-color -I. -c $in -o $out
rule pack
  command = rm -f $out && ar crs $out $in
rule link
  command = c++ $in -Lprior -L build -l data -o $out
build build/data.h: bytes raw.bin | scripts/emit.sh
build val.o: compile value.cc || build/data.h
build main.o: compile probe.cc
build build/libdata.a: pack val.o
build inspect@EXE@: link main.o | build/libdata.a
default inspect@EXE@
""".replace("@EXE@", EXE)
        graph = write(embed, "build.ninja", template)
        rules = write(root, "bytes.toml", """[embed.bytes]
format = "c-hex-string"
script = "scripts/emit.sh"
sha256 = "%s"
""" % hashlib.sha256(driver.read_bytes()).hexdigest())
        settings = ["--rules", rules, "--config", "Release"]
        denied = call(embed, "ninja", status=1, diagnostic="migration-command")
        check(denied["diagnostics"][0]["file"] == "build.ninja", "no implicit script conversion")
        snapshot = inventory(embed)
        plan = call(embed, "ninja", *settings)
        converted = targets(plan)
        app = converted["inspect" + EXE]
        generated = "cx-generated/build/data.h"
        check(app["linkOrder"] == ["data"] and
              any(u.get("archive") == "build/libdata.a" for u in app["uses"]),
              "local library resolved from an implicit archive input")
        check(converted["data"]["auxiliary"] == [generated] and
              converted["data"]["uses"][1]["embeddedHeader"] == generated and
              set(plan["inputs"]) == {"build.ninja", "scripts/emit.sh", "raw.bin"},
              "binary input, rule and generator locations")
        candidate = root / "Ninja bytes candidate"
        embedded_plan = call(embed, "ninja", *settings, "--out", candidate)
        check(inventory(embed) == snapshot and not (candidate / "scripts/emit.sh").exists() and
              not (candidate / "raw.bin").exists(), "no executable driver in the exported snapshot")
        check((candidate / generated).read_bytes() ==
              b'const char kInput[] = \n"\\x00\\xff\\x0d\\x0a\\x74\\x68\\x69\\x72'
              b'\\x74\\x65\\x65\\x6e\\x62\\x79\\x74\\x65"\n"\\x73";',
              "generated byte-string with NUL, non-UTF-8, CRLF and a partial second row")
        verify(embed, candidate)
        default = tomllib.loads((candidate / "cx.toml").read_text("utf-8"))["workspace"]["default"]
        run_app(candidate, default, "42", "--release", "--offline")
        preferred = ["libdata.dll.a", "data.dll.a"] if EXE else ["libdata.so"]
        earlier = preferred + ["libdata.a"]
        if EXE:
            earlier.extend(["data.lib", "libdata.lib", "libdata.dll", "data.dll"])
        for rel in [*("prior/" + name for name in earlier),
                    *("build/" + name for name in preferred)]:
            shadow = write(embed, rel, "untracked")
            check("probe/" + rel in call(embed, "diff", candidate, status=1)["changed"],
                  "new library invalidates search " + rel)
            call(embed, "ninja", *settings, status=1, diagnostic="migration-link")
            call(embed, "apply", candidate, "--plan", embedded_plan["plan"],
                 status=1, diagnostic="migration")
            shadow.unlink()
        ignored = ["data.lib", "libdata.so"] if EXE else ["libdata.dll.a"]
        for name in ignored:
            other = write(embed, "build/" + name, "lower priority or foreign format")
            check(not call(embed, "diff", candidate)["changed"],
                  "file cannot take precedence over selected archive " + name)
            other.unlink()
        check(inventory(embed) == snapshot, "stale library lookup cannot modify the source tree")
        if EXE:
            graph.write_text(template + "build prior/LIBDATA.DLL.A: pack main.o\n", encoding="utf8")
            call(embed, "ninja", *settings, status=1, diagnostic="migration-link")
            graph.write_text(template + "build build/libDATA.a: pack main.o\n", encoding="utf8")
            call(embed, "ninja", *settings, status=1, diagnostic="migration-link")
            check(not (embed / "unexpected").exists(), "case-insensitive Windows output conflicts")
            graph.write_text(template, encoding="utf8")
        stale = write(embed, "build/data.h", "obsolete")
        check("probe/build/data.h" in call(embed, "diff", candidate, status=1)["changed"],
              "a stale output invalidates the migration")
        call(embed, "ninja", *settings, status=1, diagnostic="migration-embed")
        stale.unlink()
        payload.write_bytes(b"updated")
        check("source/raw.bin" in call(embed, "diff", candidate, status=1)["changed"],
              "binary payload drift")
        fresh = root / "refreshed bytes"
        call(embed, "refresh", candidate, "--out", fresh)
        check((fresh / generated).read_bytes() != (candidate / generated).read_bytes(),
              "refresh replays the reviewed transform")
        for old, new, code in [
            ("main.o | build/libdata.a", "main.o || build/libdata.a", "link"),
            ("-l data", "-l unbound", "link"),
            ("rm -f $out", "rm -f main.o", "command"),
            ("kInput <", "kInput inject <", "embed"),
            ("kInput <", "not-valid <", "embed"),
            ("-I. ", "", "embed"),
            ("< $in", "< other.bin", "embed"),
            ("raw.bin | scripts", "raw.bin | raw.bin scripts", "embed"),
        ]:
            graph.write_text(template.replace(old, new), encoding="utf8")
            call(embed, "ninja", *settings, status=1, diagnostic="migration-" + code)
            check(not (embed / "unexpected").exists(), "rejected unsafe Ninja shape " + old + new)
        graph.write_text(template, encoding="utf8")
        driver.write_bytes(b"touch unexpected\n# changed")
        call(embed, "ninja", *settings, status=1, diagnostic="migration-integrity")
        check(not (embed / "unexpected").exists() and "source/scripts/emit.sh" in
              call(embed, "diff", fresh, status=1)["changed"], "generator hash and drift check")

        ninja = root / "hand written"
        write(ninja, "toolchain.ninja", r'''
pool builders
  depth = 2
rule cc
  command = $driver $flags -c $in -MD -MF $out.d -o $out
  depfile = $out.d
  deps = gcc
  pool = builders
rule library
  command = ar rcs $out $in
rule ld
  command = $driver @$out.rsp -o $out
  rspfile = $out.rsp
  rspfile_content = $in_newline $libs
rule malicious
  command = touch unexpected
''')
        write(ninja, "engine.ninja", r'''
flags = -std=c++20 -DUSE=40 -I'private include'
build value.o: cc value$ source.cpp | private$ include/api.h
build libengine.a: library value.o
''')
        write(ninja, "private include/api.h", "#pragma once\nint value();\n")
        write(ninja, "value source.cpp", '#include "api.h"\nint value(){return USE+2;}\n')
        write(ninja, "app.cpp", r'''
#include <cstdio>
#include "api.h"
#if defined(USE) || PROJECT_ID != 20
#error wrong scope
#endif
int main(){std::printf("%d\n", value());}
''')
        write(ninja, "other.cpp", "int main(){return 1;}\n")
        write(ninja, "build.ninja", r'''
ninja_required_version = 1.10
driver = c++
flags = -std=c++20 -DPROJECT_ID=20
include toolchain.ninja
subninja engine.ninja
build app.o: cc app.cpp
  flags = ${flags} $
    -I'private include'
build other.o: cc other.cpp
build stamp@EXE@: ld other.o
build bin/hello@EXE@: ld app.o libengine.a || stamp@EXE@
  libs = -pthread
build all: phony bin/hello@EXE@
build forbidden: malicious
default all
'''.replace("@EXE@", EXE))
        nout = root / "Ninja import"
        seen = inventory(ninja)
        info = call(root, "ninja", ninja / "build.ninja")
        check(set(info["inputs"]) == {"build.ninja", "engine.ninja", "toolchain.ninja"}, "included Ninja inputs")
        app = targets(info)["bin/hello" + EXE]
        check(app["linkOrder"] == ["engine"] and app["orderOnly"] == ["stamp" + EXE], "order-only edge")
        check("forbidden" not in targets(info) and not (ninja / "unexpected").exists(), "unreachable rule ignored")
        n = call(ninja, "ninja", "--out", nout)
        check(inventory(ninja) == seen, "read-only Ninja import")
        default = tomllib.loads((nout / "cx.toml").read_text("utf-8"))["workspace"]["default"]
        check(native(nout, default)["link-order"] == ["engine"], "phony root resolution")
        check(native(nout, "engine")["sources"] == ["value source.cpp"], "escaped Ninja space")
        verify(ninja, nout)
        run_app(nout, default, "42")
        call(ninja, "apply", nout, "--plan", n["plan"])
        call(ninja, "rollback", n["plan"])
        check(inventory(ninja) == seen, "exact Ninja rollback")
        with (ninja / "engine.ninja").open("a") as stream:
            stream.write("# new subgraph\n")
        check(call(ninja, "diff", nout, status=1)["changed"] == ["source/engine.ninja"], "Ninja subgraph edit detected")
        n2 = call(ninja, "refresh", nout, "--out", root / "Ninja fresh")
        check(n2["plan"] != n["plan"] and n2["frontend"] == "ninja", "Ninja refresh")
        bad = call(ninja, "ninja", "--target", "forbidden", status=1, diagnostic="migration-command")
        check(bad["diagnostics"][0]["file"] == "build.ninja" and not (ninja / "unexpected").exists(), "reject reachable producer")

        if args.generate:
            generated = root / "upstream Ninja graph"
            subprocess.run(["cmake", "-S", aurora, "-B", generated, "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Debug"],
                           env=env, capture_output=True, timeout=120, check=True)
            config = ["--from-build", generated]
            nx = call(aurora, "ninja", *config)
            check(set(targets(nx)) == set(debug), "upstream CMake and Ninja target sets")
            for name, item in targets(nx).items():
                other = debug[name]
                check(item["config"]["native"]["sources"] == other["config"]["native"]["sources"] and
                      item["linkOrder"] == other["linkOrder"] and
                      item["config"]["native"]["common"] == other["config"]["native"]["common"],
                      "CMake and Ninja inputs agree for " + name)
            generated_out = root / "generated Ninja"
            call(aurora, "ninja", *config, "--out", generated_out)
            verify(aurora, generated_out, *config)
            run_app(generated_out, "thumb", "128")
            call(aurora, "diff", generated_out, status=1)
            with (generated / "CMakeFiles/rules.ninja").open("a") as stream:
                stream.write("# changed rule file\n")
            check("build/CMakeFiles/rules.ninja" in call(aurora, "diff", generated_out, *config, status=1)["changed"],
                  "external Ninja graph drift")

        project, mirror, archive = registry_fixture(root / "mapping")
        for language, rule in [("cmake", "rules.toml"), ("ninja", "n-rules.toml"),
                               ("xmake", "x-rules.toml")]:
            imported = root / ("mapped " + language)
            record = call(project, language, "--rules", project.parent / rule, "--out", imported)
            check(record["imports"]["calc"]["dependency"] == "bcr:mathlib@1.0.0" and
                  record["pendingFetch"] and not (imported / "cx.lock").exists(),
                  language + " package mapping without network access")
            call(project, "verify", imported, "--allow-build", status=1)
            fetch = [cx, "pkg", "fetch", "--workspace", "--archive-for", "bcr:mathlib@1.0.0",
                     "--index-dir", mirror, "--offline", "--json", "--archive"]
            corrupt = write(root, "bad.zip", "invalid")
            denied = subprocess.run([*fetch, corrupt], cwd=imported, env=env, capture_output=True, timeout=90)
            check(denied.returncode != 0 and not (imported / "cx.lock").exists(),
                  language + " rejects changed registry archive")
            subprocess.run([*fetch, archive], cwd=imported, env=env, capture_output=True,
                           timeout=90, check=True)
            result = verify(project, imported)
            check(len(result["lock"]) == 64 and result["dependencies"] == "offline",
                  language + " locked external source")
            app = tomllib.loads((imported / "cx.toml").read_text("utf8"))["workspace"]["default"]
            run_app(imported, app, "42")
            original_lock = (imported / "cx.lock").read_bytes()
            plan = record["plan"]
            write(imported, "cx.lock", "{}")
            call(project, "apply", imported, "--plan", plan, status=1)
            check(not (project / "cx.toml").exists(), language + " requires verified lock at apply")
            (imported / "cx.lock").write_bytes(original_lock)
            existing = write(project, "cx.lock", "unrelated")
            call(project, "apply", imported, "--plan", plan, status=1)
            check(existing.read_text() == "unrelated", language + " protects existing lock")
            existing.unlink()
            call(project, "apply", imported, "--plan", plan)
            check(existing.read_bytes() == original_lock, language + " applies verified lock")
            existing.write_text("edited")
            call(project, "rollback", plan, status=1)
            check(existing.read_text() == "edited" and (project / "cx.toml").exists(),
                  language + " rollback protects user edits")
            existing.write_bytes(original_lock)
            call(project, "rollback", plan)
            check(not existing.exists() and not (project / "cx.toml").exists(),
                  language + " rolls back verified lock")
        source = project / "CMakeLists.txt"
        body = source.read_text()
        for constraint in ["2.0", "0.9 EXACT", "1.0 COMPONENTS audio"]:
            source.write_text(body.replace("1.0 EXACT", constraint))
            call(project, "cmake", "--rules", project.parent / "rules.toml",
                 status=1, diagnostic="migration-package")
            passed.append("reject incompatible package request " + constraint)
        source.write_text(body)

        call(project, "xmake", status=1, diagnostic="migration-package")
        source = project / "xmake.lua"
        body = source.read_text()
        for constraint in ["^2.1.0", "1.2.x", "<1.0", "branch-master"]:
            source.write_text(body.replace(">=1.0.0 <2.0.0", constraint))
            call(project, "xmake", "--rules", project.parent / "x-rules.toml",
                 status=1, diagnostic="migration-package")
            passed.append("reject incompatible Xmake package " + constraint)
        source.write_text(body)

        if args.fmt:
            upstream = args.fmt.resolve(strict=True)
            candidate = root / "fmt"
            metadata = call(upstream, "cmake", "--target", "fmt", "--config", "Release",
                            "-DFMT_MASTER_PROJECT=OFF", "-DFMT_INSTALL=OFF", "--out", candidate)
            check(metadata["version"] == "11.1.4", "computed fmt version from its public header")
            check(set(metadata["origins"]) == {"fmt"} and
                  set(native(candidate, "fmt")["sources"]) == {"src/os.cc", "src/format.cc"},
                  "fmt upstream source program")
            verify(upstream, candidate)
            consumer = write(root, "consumer.cpp", r'''
#include <fmt/format.h>
int main() { return fmt::format("{} + {} = {}", 17, 25, 42) != "17 + 25 = 42"; }
''')
            library = next((candidate / ".cx/native").rglob("libfmt.a"))
            app_path = root / ("consumer" + EXE)
            subprocess.run([args.cxc or "cxc", "-std=c++29", consumer, "-I" + str(candidate / "include"),
                            library, "-o", app_path], cwd=root, env=env, timeout=360, check=True)
            check(subprocess.run([app_path], env=env, timeout=30).returncode == 0, "C++29 consumer of migrated library")

        failures = [
            ("CMakeLists.txt", "project(X)\nexecute_process(COMMAND touch escaped)\n", "command"),
            ("CMakeLists.txt", "project(X)\nadd_custom_command(OUTPUT one COMMAND touch escaped)\n", "command"),
            ("CMakeLists.txt", "project(X)\nmessage(STATUS \"$ENV{HOME}\")\n", "environment"),
            ("CMakeLists.txt", "project(X)\ninclude(CMakeLists.txt)\n", "cycle"),
            ("CMakeLists.txt", "if(ON)\nadd_executable(foo hello.cpp)\n", "syntax"),
            ("CMakeLists.txt", "add_executable(foo ../consumer.cpp)\n", "path"),
            ("CMakeLists.txt", "add_executable(foo hello.cpp)\ntarget_compile_options(foo PRIVATE -fplugin=bad)\n", "option"),
            ("CMakeLists.txt", "add_executable(foo hello.cpp)\ntarget_compile_definitions(foo PRIVATE SECRET=hidden)\n", "private"),
            ("CMakeLists.txt", "add_executable(foo hello.cpp)\ntarget_compile_options(foo PRIVATE \"$<ABSENT:1>\")\n", "generator"),
            ("CMakeLists.txt", "file(WRITE escaped body)\n", "side-effect"),
            ("CMakeLists.txt", "add_library(foo STATIC hello.cpp)\ntarget_link_libraries(foo PRIVATE foo)\n", "cycle"),
            ("CMakeLists.txt", "add_executable(foo hello.cpp)\nif(1)\ninclude(unknown)\nendif()\n", "include"),
            ("build.ninja", "include build.ninja\n", "cycle"),
            ("build.ninja", "rule cc\n  command = c++ -o $out $in\nbuild x: cc hello.cpp || loop\nbuild loop: phony loop\ndefault x\n", "cycle"),
            ("build.ninja", "rule cc\n  command = c++ $command -o $out $in\nbuild x: cc hello.cpp\n", "cycle"),
            ("build.ninja", "rule link\n  command = c++ -o $out -lm $in\nbuild x: link hello.cpp\n", "link"),
            ("build.ninja", "build x: no_rule hello.cpp\n", "rule"),
            ("build.ninja", "build x: phony x\ndefault x\n", "cycle"),
            ("build.ninja", "build x: phony\nbuild x: phony\n", "duplicate"),
            ("build.ninja", "rule r\n  command = touch escaped\nbuild target: r\n", "command"),
            ("build.ninja", "rule r\n  command = c++ -o $out $in && touch escaped\nbuild target: r hello.cpp\n", "command"),
            ("build.ninja", "rule r\n  command = c++ -o $out @undeclared\nbuild target: r hello.cpp\n", "command"),
            ("build.ninja", "rule r\n  command = c++ -o x $in\nbuild y: r hello.cpp\n", "command"),
            ("build.ninja", "rule r\n  command = c++ -o $out $in\nbuild y: r ../consumer.cpp\n", "path"),
        ]
        invalid = root / "broken"
        write(invalid, "hello.cpp", "int main(){}\n")
        for i, (name, body, code) in enumerate(failures):
            language = "cmake" if name.startswith("C") else "ninja"
            write(invalid, name, body)
            bad_out = root / "no export on error"
            info = call(invalid, language, "--out", bad_out, status=1, diagnostic="migration-" + code)
            check(not (invalid / "escaped").exists() and not bad_out.exists() and
                  "hidden" not in str(info), f"{language} rejects {code} [{i+1}]")

    finish()


if __name__ == "__main__":
    main()
