#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Read existing compile commands as evidence. Never execute a database entry."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
PRIVATE = "private-value-do-not-copy-791b"
EXE = ".exe" if os.name == "nt" else ""


def write(file, contents):
    file.parent.mkdir(exist_ok=True, parents=True)
    file.write_text(contents, encoding="utf8")
    return file


def database(path, data):
    return write(path, json.dumps(data, indent=2) + "\n")


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", type=Path, required=True)
    parser.add_argument("--cxc", type=Path)
    parser.add_argument("--work", type=Path)
    parser.add_argument("--generate", choices=["cmake", "ninja", "xmake"], action="append",
                        help="also export a database with an installed upstream tool")
    parser.add_argument("--xmake", type=Path)
    parser.add_argument("--validate", action="store_true")
    parser.add_argument("--samples", type=Path)
    parser.add_argument("--out", type=Path)
    args = parser.parse_args()
    cx = args.cx.resolve(strict=True)
    if args.work:
        args.work.mkdir(exist_ok=True, parents=True)
    if args.samples:
        args.samples.mkdir(exist_ok=True, parents=True)
    if args.validate:
        from jsonschema import Draft202012Validator
        schema = json.loads((ROOT / "schema/automation.schema.json").read_bytes())
        Draft202012Validator.check_schema(schema)
        validator = Draft202012Validator(schema)
    env = {k: v for k, v in os.environ.items() if not k.startswith("CX_")}
    if args.cxc:
        env["CX_CXC"] = str(args.cxc.resolve(strict=True))

    checks = []
    count = 0

    def check(condition, label, detail=None):
        if not condition:
            raise RuntimeError((label, str(detail)[:1200]))
        checks.append(label)

    with tempfile.TemporaryDirectory(prefix="commands under review ", dir=args.work) as temp:
        base = Path(temp).resolve()
        empty = base / "empty"
        empty.mkdir()
        source = base / "source"
        source.mkdir()
        env.update(HOME=str(base), XDG_CONFIG_HOME=str(base / "config"),
                   XDG_CACHE_HOME=str(base / "cache"), CX_SDK_STORE=str(base / "sdk"),
                   CX_TARGET_STORE=str(base / "targets"), NO_COLOR="1", CCACHE_DISABLE="1",
                   XMAKE_GLOBALDIR=str(base / "xmake-home"), XMAKE_CONFIGDIR=str(base / "xconfig"),
                   CMAKE_BUILD_PARALLEL_LEVEL="1")

        def run(*words, status=0, build=False):
            nonlocal count
            chosen = env if build else dict(env, PATH=str(empty))
            if not build:
                chosen.pop("CX_CXC", None)
            proc = subprocess.run([cx, "migrate", *map(str, words), "--json"], cwd=source, env=chosen,
                                  capture_output=True, timeout=360)
            count += 1
            try:
                data = json.loads(proc.stdout)
            except ValueError as exc:
                raise RuntimeError((words, proc.returncode, proc.stdout[-400:],
                                    proc.stderr[-520:])) from exc
            if PRIVATE.encode() in proc.stdout + proc.stderr:
                raise RuntimeError("private reference data in tool output")
            if args.validate:
                errors = list(validator.iter_errors(data))
                if errors:
                    raise ValueError((words, str(errors[0])[:1600]))
            if args.samples:
                (args.samples / f"{count:04d}.json").write_bytes(proc.stdout)
            if proc.returncode != status:
                raise RuntimeError((words, status, proc.returncode, str(data)[:1400], proc.stderr[-500:]))
            return data

        def verify(out, *dbs, status=0):
            records = [item for db in dbs for item in ("--reference-commands", db)]
            return run("verify", out, "--allow-build", "-j", "1", *records, status=status, build=True)

        db = base / "existing compile_commands.json"
        target = base / "candidate"
        write(source / "main.c", '#include "api.h"\nint main(void){return BRIDGE != API;}\n')
        write(source / "include/api.h", "#define API 42\n")
        (source / "other").mkdir()
        project = """cmake_minimum_required(VERSION 3.15)
project(covered LANGUAGES C)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_EXTENSIONS OFF)
add_executable(hello main.c)
target_compile_definitions(hello PRIVATE BRIDGE=42)
target_include_directories(hello PRIVATE include other)
target_compile_options(hello PRIVATE -Wall)
"""
        script = write(source / "CMakeLists.txt", project)
        release = run("cmake", "--config", "Release", "--out", target)
        plan = release["plan"]
        flags = ["gcc", "-DNDEBUG=1", "-I", "./include", "-Iother", "-O3", "-DBRIDGE=42",
                 "-Wall", "-std=c11", "-MD", "-MF", "main.d", "-c", "main.c", "-o", "main.o"]
        row = {"directory": str(source), "file": "main.c", "arguments": flags}
        cmd = dict(directory=source.as_posix(), file=(source / "main.c").as_posix(),
                   command='cc -DNDEBUG -DBRIDGE=42 -O3 -Iinclude -Iother -Wall -std=c11 '
                           '-c "main.c" -o "main file.o"')
        database(db, [row])
        denied = run("verify", target, "--reference-commands", db, status=1)
        check(denied["error"]["code"] == "permission", "candidate compiler needs approval")
        for args_ in [("cmake",), ("diff", target)]:
            denied = run(*args_, "--reference-commands", db, status=1)
            check(denied["error"]["code"] == "migration", "option limited to verify " + args_[0])
        denied = run("verify", target, "--allow-build", "--reference-commands", db,
                     "--from-build", base / "unused", status=1)
        check(denied["error"]["code"] == "migration", "no CMake replay in database mode")

        def examine(rows, status, comment, issue=None):
            database(db, rows)
            original = digest(db)
            matches = status == "match"
            result = verify(target, db, status=0 if matches else 1)
            detail = result["profiles"]["Release"]["referenceCommands"]
            check(result["canStage"] == result["referenceCommandsPassed"] == matches and
                  detail["status"] == status and not detail["executed"] and
                  detail["databaseSha256"] == original == digest(db) and
                  str(source) not in str(detail) and
                  (not issue or any(event.get("reason") == issue for event in detail["items"])),
                  comment, detail)
            return detail

        check(examine([row], "match", "structured arguments")["matched"] == 1,
              "one logical source")
        examine([cmd], "match", "quoted command with separated flags")
        variants = [
            (["-I", "./include", "-Iother"], ["-Iother", "-Iinclude"], "includes"),
            (["-O3"], ["-O2"], "optimization"),
            (["-Wall"], ["-Wextra"], "warnings"),
            (["-Wall"], ["-Wall", "-m32"], "machine"),
            (["-std=c11"], ["-std=gnu11"], "standard"),
            (["-DBRIDGE=42"], [f"-DAPI_TOKEN={PRIVATE}"], "definitions"),
        ]
        for old, new, dimension in variants:
            i = flags.index(old[0])
            args_ = flags[:i] + new + flags[i + len(old):]
            altered = examine([dict(row, arguments=args_)], "different", "changed " + dimension)
            check(altered["items"][0]["dimensions"] == [dimension],
                  "isolated dimension " + dimension, altered)
        missing = examine([], "different", "missing source record")
        check(missing["items"] == [{"kind": "candidate-only", "target": "hello", "source": "main.c"}],
              "source and target of missing command")
        foreign = dict(row, file="other.c", arguments=["other.c" if x == "main.c" else x for x in flags])
        extra = examine([row, foreign], "different", "additional source")
        check(extra["items"] == [{"kind": "reference-only", "record": 2}],
              "external file names not copied")
        examine([row, row], "incomplete", "unqualified duplicate source", "ambiguous-source")
        marker = source / "unexpected"
        rsp = write(source / "unread.rsp", " ".join(flags[1:]))
        for item, reason in [
            (dict(row, arguments=["gcc", "@unread.rsp"]), "response-file"),
            (dict(row, arguments=["cl.exe", "/c", "main.c"]), "driver-dialect"),
            (dict(row, arguments=["ccache", *flags]), "driver-dialect"),
            (dict(row, directory="."), "working-directory"),
            (dict(row, output=False), "output-identity"),
            (dict(row, directory=str(source / ("a" * 5000)),
                  file=str(source / "main.c"),
                  arguments=[str(source / x) if x == "main.c" else x for x in flags] +
                            ["-Idup"] * 140), "normalization-limit"),
            (dict(row, arguments=[*flags, "-DBINARY=zero\0byte"]), "shell-or-environment"),
            (dict(row, arguments=[*flags, "-DNL=line\nline"]), "shell-or-environment"),
            (dict(row, arguments=[*flags, *["-Wall"] * 4096]), "argument-list"),
            (dict(row, arguments=[x for x in flags if not x.startswith("-std=")]), "implicit-standard"),
            (dict(row, arguments=[*flags, "-fplugin=private.so"]), "unsupported-option"),
            (dict(row, arguments=[*flags, "-I../other"]), "external-include"),
            (dict(row, file="../unrelated.c"), "external-source"),
            (dict(row, arguments=[*flags, "-DNAME=%PROJECT_NAME%"]), "shell-or-environment"),
            (dict(cmd, command=cmd["command"] + " && touch unexpected"), "shell-or-environment"),
            (dict(cmd, command=cmd["command"] + " -DV=$VALUE"), "shell-or-environment"),
            (dict(row, command="touch unexpected"), "command-shape"),
        ]:
            examine([item], "incomplete", "uncovered " + reason, reason)
        check(not marker.exists() and rsp.read_text() == " ".join(flags[1:]),
              "no shell command and no response file modification")
        truncation = examine([row] + [dict(row, arguments=["gcc", "@unread.rsp"], file=f"unknown{i}.c")
                              for i in range(146)], "incomplete", "bounded details")
        check(truncation["truncated"] and len(truncation["items"]) == 128 and
              truncation["uncovered"] == 146, "complete counts despite truncation", truncation)
        denied = run("apply", target, "--plan", plan, status=1)
        check(not (source / "cx.toml").exists() and denied["error"]["code"] == "migration",
              "an inconclusive comparison blocks apply")
        examine([row], "match", "new successful comparison")
        for content in ['[{"file":"' + PRIVATE + '","file":"x"}]', '{' + PRIVATE,
                        '[' * 12 + ']' * 12, '[{}' + ',{}' * 50000 + ']']:
            write(db, content)
            failed = verify(target, db, status=1)
            check(failed["error"]["code"] == "migration-reference", "malformed database rejected")
        with db.open("wb") as file:
            file.truncate(32 * 1024 * 1024 + 1)
        failed = verify(target, db, status=1)
        check(failed["error"]["code"] == "migration-reference", "oversize input rejected")
        volatile = database(target / ".cx" / "commands.json", [row])
        before = digest(volatile)
        failed = verify(target, volatile, status=1)
        check(failed["error"]["code"] == "migration" and before == digest(volatile),
              "candidate build state cannot serve as evidence")
        run("apply", target, "--plan", plan, status=1)
        check(not (source / "cx.toml").exists(), "old approval invalidated by failed recheck")

        fake = write(base / "reference only" / ("gcc" + EXE),
                     '#!/bin/sh\ntouch "' + str(marker) + '"\nexit 4\n')
        fake.chmod(0o755)
        examine([dict(row, arguments=[str(fake), *flags[1:]])], "match",
                "driver syntax only, implementation outside scope")
        check(not marker.exists(), "database driver never started")

        matrix = base / "matrix"
        run("cmake", "--out", matrix)
        debug = dict(row, arguments=["-g" if x == "-O3" else x for x in flags if x != "-DNDEBUG=1"])
        debug_db = database(base / "debug.json", [debug])
        release_db = database(base / "release.json", [row])
        qualified = verify(matrix, "Debug=" + str(debug_db), "Release=" + str(release_db))
        check(qualified["canStage"] and len(qualified["profiles"]) == 2 and
              all(p["referenceCommands"]["matched"] == 1 for p in qualified["profiles"].values()),
              "separate per-profile databases", qualified)
        same = database(base / "matrix.json", [dict(row, configuration="Release"),
                                               dict(debug, configuration="Debug")])
        combined = verify(matrix, same)
        check(combined["referenceCommandsPassed"] and
              all(p["referenceCommands"]["otherConfigurations"] == 1
                  for p in combined["profiles"].values()), "shared database with configuration labels")
        unknown = verify(matrix, release_db, status=1)
        check(all(p["referenceCommands"]["items"][0]["reason"] == "configuration-unknown"
                  for p in unknown["profiles"].values()), "no inference from flags in unlabeled profiles")
        partial = verify(matrix, "Debug=" + str(debug_db), status=1)
        check(partial["profiles"]["Debug"]["referenceCommands"]["status"] == "match" and
              partial["profiles"]["Release"]["referenceCommands"]["items"][0]["reason"] ==
              "missing-configuration", "explicit missing profile")
        duplicate = verify(matrix, "Debug=" + str(debug_db), "Debug=" + str(release_db), status=1)
        check(duplicate["error"]["code"] == "migration-reference", "duplicate profile rejected")
        if os.name != "nt":
            symlink = base / "commands.link"
            symlink.symlink_to(db)
            denied = verify(target, symlink, status=1)
            check(denied["error"]["code"] == "migration-reference", "database symlink rejected")

        write(script, project + """add_executable(second main.c)
target_compile_definitions(second PRIVATE BRIDGE=17)
target_include_directories(second PRIVATE include other)
target_compile_options(second PRIVATE -Wall)
""")
        pair = base / "paired"
        run("cmake", "--config", "Release", "--out", pair)
        other = dict(row, arguments=["-DBRIDGE=17" if x == "-DBRIDGE=42" else x for x in flags])
        database(db, [dict(other, output="CMakeFiles/second.dir/main.c.o"),
                      dict(row, output="CMakeFiles/hello.dir/main.c.o")])
        compared = verify(pair, db)
        check(compared["profiles"]["Release"]["referenceCommands"]["matched"] == 2,
              "pair repeated source by target rather than array order")
        database(db, [dict(other, target="hello"), dict(row, target="second")])
        wrong = verify(pair, db, status=1)
        check(wrong["profiles"]["Release"]["referenceCommands"]["differences"] == 2,
              "the same set of commands assigned to the wrong targets differs")
        database(db, [other, row])
        ambiguous = verify(pair, db, status=1)
        check(ambiguous["profiles"]["Release"]["referenceCommands"]["status"] == "incomplete",
              "multiple unlabeled commands are never collapsed")
        original_source = (source / "main.c").read_text(encoding="utf8")
        write(source / "main.c", """#include <stdio.h>
#include <stdlib.h>
int main(void) {
    const char *file = getenv("REFERENCE_TEST_PATH");
    FILE *f = file ? fopen(file, "wb") : NULL;
    if (!f) return 1;
    fputs("[]", f);
    return fclose(f) == 0 ? 0 : 2;
}
""")
        write(script, project + "enable_testing()\nadd_test(NAME change COMMAND hello)\n")
        changed = base / "change"
        change = run("cmake", "--config", "Release", "--out", changed)
        database(db, [row])
        before = digest(db)
        env["REFERENCE_TEST_PATH"] = str(db)
        waiting = verify(changed, db)
        check(waiting["referenceCommandsPassed"] and not waiting["canStage"] and
              digest(db) == before, "tests still require separate approval")
        result = run("verify", changed, "--allow-build", "--allow-tests", "-j", "1",
                     "--reference-commands", db, status=1, build=True)
        env.pop("REFERENCE_TEST_PATH")
        profile = result["profiles"]["Release"]
        detail = profile["referenceCommands"]
        check(profile["tests"] == "pass" and not result["referenceCommandsPassed"] and
              not result["canStage"] and detail["matched"] == 1 and
              detail["databaseSha256"] == before and before != digest(db) and
              detail["status"] == "incomplete" and detail["items"][0]["reason"] == "database-changed",
              "a changed database blocks approval even after settings and tests pass", profile)
        run("apply", changed, "--plan", change["plan"], status=1)
        check(not (source / "cx.toml").exists(), "apply rejects changed evidence")
        write(source / "main.c", original_source)
        write(script, project)

        # Optional reference producers run only here. The interpreter still
        # receives an empty tool path and the verifier receives data files.
        generated = []
        for language in args.generate or []:
            output = base / (language + " reference")
            output.mkdir()
            upstream = output / "compile_commands.json"
            config = "Release"
            if language == "cmake":
                command = ["cmake", "-S", source, "-B", output, "-G", "Ninja",
                           "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON"]
            elif language == "ninja":
                write(source / "build.ninja", """rule cc
  command = gcc -Wall -DBRIDGE=42 -Iinclude -Iother -O3 -DNDEBUG -std=c11 -c $in -o $out
rule link
  command = gcc $in -o $out
build main.o: cc main.c
build hello@EXE@: link main.o
default hello@EXE@
""".replace("@EXE@", EXE))
                command = ["ninja", "-t", "compdb", "cc"]
            elif language == "xmake":
                config = "Debug"
                write(source / "xmake.lua", """set_project("covered")
target("hello")
    set_kind("binary")
    set_languages("c11")
    set_symbols("debug")
    set_optimize("none")
    set_warnings("all")
    add_defines("BRIDGE=42")
    add_includedirs("include", "other")
    add_files("main.c")
""")
                xmake = args.xmake.resolve(strict=True) if args.xmake else "xmake"
                subprocess.run([xmake, "f", "-c", "-y", "-m", "debug"], cwd=source, env=env,
                               capture_output=True, check=True, timeout=180)
                command = [xmake, "project", "-k", "compile_commands", output]
            else:
                raise ValueError(language)
            result = subprocess.run(command, cwd=source, env=env, capture_output=True, timeout=180)
            if result.returncode:
                raise RuntimeError((language, result.stderr[-320:], result.stdout[-320:]))
            if language == "ninja":
                upstream.write_bytes(result.stdout)
            initial = digest(upstream)
            tree = base / (language + " candidate")
            run(language, "--config", config, "--out", tree)
            res = verify(tree, upstream)
            record = res["profiles"][config]["referenceCommands"]
            check(initial == digest(upstream) == record["databaseSha256"] and
                  res["referenceCommandsPassed"] and record["matched"] == 1,
                  "actual " + language + " compilation database")
            generated.append(language)
    report = {"format": "cx-migration-reference-tests/1", "commands": count,
              "checks": checks, "generated": generated}
    if args.out:
        write(args.out, json.dumps(report, indent=2) + "\n")
    print(f"Passed {len(checks)} reference checks over {count} commands. "
          f"Original databases {', '.join(generated) or 'not requested'}.")


if __name__ == "__main__":
    main()
