#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Check pre-staged install files without executing generators or install scripts."""
import argparse
import hashlib
import json
import os
import shutil
import stat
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


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", type=Path, required=True)
    parser.add_argument("--cxc", type=Path)
    parser.add_argument("--work", type=Path,
                        help="Scratch parent; use a native Unix filesystem for Linux permission checks")
    parser.add_argument("--generate", action="store_true", help="also install the local CMake fixture")
    parser.add_argument("--validate", action="store_true")
    parser.add_argument("--samples", type=Path)
    parser.add_argument("--out", type=Path)
    args = parser.parse_args()
    cx = args.cx.resolve(strict=True)
    cx_digest = digest(cx)
    cxc = args.cxc.resolve(strict=True) if args.cxc else None
    cxc_digest = digest(cxc) if cxc else None
    if args.work:
        args.work.mkdir(exist_ok=True, parents=True)
    if args.samples:
        args.samples.mkdir(exist_ok=True, parents=True)
    if args.validate:
        from jsonschema import Draft202012Validator
        schema = json.loads((ROOT / "schema/automation.schema.json").read_bytes())
        Draft202012Validator.check_schema(schema)
        validator = Draft202012Validator(schema)
    env = {k: v for k, v in os.environ.items()
           if not k.startswith(("CX_", "CMAKE_")) and k not in {"DESTDIR", "CC", "CXX", "CFLAGS"}}
    if cxc:
        env["CX_CXC"] = str(cxc)

    checks = []
    count = 0

    def check(condition, label, detail=None):
        if not condition:
            raise RuntimeError((label, str(detail)[:1200]))
        checks.append(label)

    with tempfile.TemporaryDirectory(prefix="stage checks ", dir=args.work) as temp:
        base = Path(temp).resolve()
        empty = base / "empty"
        empty.mkdir()
        source = base / "source"
        source.mkdir()
        env.update(HOME=str(base), XDG_CONFIG_HOME=str(base / "config"),
                   XDG_CACHE_HOME=str(base / "cache"), CX_SDK_STORE=str(base / "sdk"),
                   CX_TARGET_STORE=str(base / "targets"), NO_COLOR="1", CCACHE_DISABLE="1",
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
                raise RuntimeError("private file data in tool output")
            if args.validate:
                errors = list(validator.iter_errors(data))
                if errors:
                    raise ValueError((words, str(errors[0])[:1600]))
            if args.samples:
                (args.samples / f"{count:04d}.json").write_bytes(proc.stdout)
            if proc.returncode != status:
                raise RuntimeError((words, status, proc.returncode, str(data)[:1400], proc.stderr[-500:]))
            return data

        def snapshot(*dirs):
            return {str(p): (digest(p), stat.S_IMODE(p.stat().st_mode), p.stat().st_mtime_ns)
                    for root in dirs for p in root.rglob("*") if p.is_file()}

        project = write(source / "CMakeLists.txt", """cmake_minimum_required(VERSION 3.15)
project(staged VERSION 2.3.4 LANGUAGES C)
add_executable(hello main.c)
install(TARGETS hello EXPORT ToolTargets RUNTIME DESTINATION bin)
install(EXPORT ToolTargets FILE ToolTargets.cmake NAMESPACE Tool:: DESTINATION lib/cmake/Tool)
install(FILES ToolConfig.cmake ToolConfigVersion.cmake DESTINATION lib/cmake/Tool)
install(FILES tool.h DESTINATION include)
install(FILES tool.pc DESTINATION lib/pkgconfig)
""")
        marker = base / "MUST_NOT_RUN"
        write(source / "main.c", "int main(void){return 42 != 42;}\n")
        write(source / "tool.h", "#define TOOL_VERSION 23\n")
        write(source / "ToolConfig.cmake", f'file(WRITE "{marker.as_posix()}" "{PRIVATE}")\n')
        write(source / "ToolConfigVersion.cmake", 'set(PACKAGE_VERSION "2.3.4")\n')
        write(source / "tool.pc", "Name: tool\nVersion: 2.3.4\n")
        out = base / "candidate"
        plan = run("cmake", "--config", "Release", "--out", out)
        left, right = base / "reference stage", base / "candidate stage"
        left.mkdir()
        right.mkdir()
        original = base / "install_manifest.txt"
        relative = base / "candidate.txt"
        cmd = ("install-check", out, "--reference-prefix", left, "--candidate-prefix", right)
        lists = ("--reference-manifest", original, "--candidate-manifest", relative)
        name = "hello" + EXE

        def audit(*options, expect="match"):
            data = run(*cmd, *options, status=int(expect != "match"))
            if (data.get("status") != expect or data["format"] != "cx-install-comparison/1"
                    or data["configuration"] != "Release" or data["plan"] != plan["plan"]
                    or data["abiVerified"] or data["installationVerified"] or data["executed"]
                    or marker.exists() or base.as_posix() in json.dumps(data)):
                raise RuntimeError(("expected", expect, str(data)[:1400]))
            return data

        def reject(label, *words, code="migration-install"):
            result = run(*words, status=1)
            check(result.get("error", {}).get("code") == code, label, result)
            return result

        def by_path(data):
            return {r["path"]: r for r in data["files"]}

        def upstream(*argv):
            proc = subprocess.run(["cmake", *map(str, argv)], cwd=source, env=env,
                                  capture_output=True, timeout=240)
            if proc.returncode:
                raise RuntimeError((argv, proc.stdout[-520:], proc.stderr[-1000:]))

        check(not audit(expect="incomplete")["files"], "empty prefixes are incomplete")
        if args.generate:
            compiled = base / "upstream build"
            upstream("-S", source, "-B", compiled, "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release")
            upstream("--build", compiled, "--parallel", 1)
            upstream("--install", compiled, "--prefix", left)
            shutil.copyfile(compiled / "install_manifest.txt", original)
            upstream("--install", compiled, "--prefix", right)
        else:
            for file, dest in [("ToolConfig.cmake", "lib/cmake/Tool"),
                               ("ToolConfigVersion.cmake", "lib/cmake/Tool"),
                               ("tool.h", "include"), ("tool.pc", "lib/pkgconfig")]:
                (left / dest).mkdir(exist_ok=True, parents=True)
                shutil.copyfile(source / file, left / dest / file)
            write(left / "lib/cmake/Tool/ToolTargets.cmake", "# file list\n")
            write(left / "lib/cmake/Tool/ToolTargets-release.cmake", "# release only\n")
            write(left / "bin" / name, "fixture").chmod(0o755)
            shutil.copytree(left, right, dirs_exist_ok=True)
            write(original, "\n".join(p.as_posix() for p in left.rglob("*") if p.is_file()))

        paths = sorted(p.relative_to(right).as_posix() for p in right.rglob("*") if p.is_file())
        content = b"\xef\xbb\xbf" + "\r\n".join(paths).encode("utf8") + b"\r\n"
        relative.write_bytes(content)
        before = snapshot(source, out, left, right)
        report = audit(*lists)
        check(before == snapshot(source, out, left, right) and not (out / ".cx").exists(),
              "read-only audit before verification")
        check(report["reference"]["manifestSha256"] == digest(original)
              and report["candidate"]["manifestSha256"] == digest(relative)
              and report["reference"]["entries"] == report["candidate"]["listed"] == len(paths)
              and report["counts"]["identical"] == len(paths) and not report["omitted"],
              "absolute CMake and relative UTF-8 BOM lists with CRLF")
        check(report["categories"] == {k: {"identical": n} for k, n in [
            ("executable", 1), ("cmake-config", 1), ("cmake-targets", 2),
            ("cmake-version", 1), ("pkg-config", 1), ("header", 1)]},
              "exported targets, release fragment, configuration, version, header, tool and pkg-config",
              report["categories"])
        check(report["products"]["record"] == "unavailable" and
              report["products"]["outputs"][0]["status"] == "not-recorded",
              "matching files are not evidence of a CX build")
        check(all(row["reference"]["sha256"] == digest(right / row["path"]) ==
                  row["candidate"]["sha256"] for row in report["files"]), "independent digests")
        check(audit()["counts"] == report["counts"], "compare trees without a manifest")
        oversize = right / "oversize"
        with oversize.open("wb") as stream:
            stream.truncate(256 * 1024 * 1024 + 1)
        reject("oversized regular file is refused before reading", *cmd)
        oversize.unlink()
        row = next(x for x in paths if x.endswith("ToolTargets.cmake"))
        config = "lib/cmake/Tool/ToolConfig.cmake"
        (right / row).unlink()
        (right / config).unlink()
        write(right / "include/tool.h", "#define TOOL_VERSION 99\n")
        write(right / "lib/pkgconfig/additional.pc", PRIVATE)
        mismatch = audit(*lists, expect="different")
        files = by_path(mismatch)
        check(mismatch["counts"] == {"absent": 0, "identical": len(paths) - 3, "changed": 1,
                                      "missing": 2, "extra": 1, "uncovered": 0, "manifestIssues": 3}
              and files[config]["status"] == files[row]["status"] == "missing"
              and files[row]["issues"] == ["candidate-missing"]
              and files["include/tool.h"]["issues"] == ["content"]
              and files["lib/pkgconfig/additional.pc"]["issues"] == ["candidate-unlisted"],
              "missing exports, modified header and unexpected metadata", mismatch["counts"])
        (right / "lib/pkgconfig/additional.pc").unlink()
        for rel in (row, config, "include/tool.h"):
            shutil.copyfile(left / rel, right / rel)
        relative.write_bytes(content + b"include/missing.h\r\n")
        stale = audit(*lists, expect="different")
        check(stale["counts"]["absent"] == 1 and
              by_path(stale)["include/missing.h"]["issues"] == ["candidate-missing"],
              "a manifest-only entry missing from both trees cannot match")
        relative.write_bytes(content.replace(b"include/tool.h\r\n", b""))
        missing = audit(*lists, expect="different")
        check(missing["counts"]["manifestIssues"] == 1 and
              by_path(missing)["include/tool.h"]["issues"] == ["candidate-unlisted"],
              "complete inventory detects manifest omissions")
        relative.write_bytes(content)

        checked = run("verify", out, "--allow-build", "-j", "1", build=True)
        recorded = checked["profiles"]["Release"]["outputs"]["hello"]
        evidence = out / ".cx/verified-migration.json"
        saved = evidence.read_bytes()
        state = "same-bytes" if digest(right / "bin" / name) == recorded["sha256"] else "different-bytes"
        check(audit(*lists)["products"]["outputs"][0]["status"] == state,
              "checked candidate bytes reported separately from payload match")
        built = next(p for p in (out / ".cx").rglob(name)
                     if p.is_file() and digest(p) == recorded["sha256"])
        shutil.copy2(built, right / "bin" / name)
        staged = audit(*lists, expect="match" if state == "same-bytes" else "different")
        product = staged["products"]["outputs"][0]
        check(product["installHint"] and product["status"] == "same-bytes" and
              product["recordedSha256"] == product["stagedSha256"] == recorded["sha256"],
              "independently staged migrated output matches verified build record")
        shutil.copy2(left / "bin" / name, right / "bin" / name)
        (right / "other").mkdir()
        shutil.copy2(built, right / "other" / name)
        check(audit(expect="different")["products"]["outputs"][0]["status"] == "ambiguous",
              "duplicate installed basenames remain ambiguous")
        (right / "other" / name).unlink()
        (right / "other").rmdir()
        before = snapshot(source, out, left, right)
        check(audit()["products"]["record"] == "recorded" and
              saved == evidence.read_bytes() and before == snapshot(source, out, left, right),
              "audit cannot change verification state")
        altered = json.loads(saved)
        altered["plan"] = "0" * 64
        write(evidence, json.dumps(altered))
        check(audit()["products"]["record"] == "other-plan", "no reuse of other plans")
        evidence.write_bytes(saved)
        choice = base / "two configurations"
        run("cmake", "--out", choice)
        dual = ("install-check", choice, *cmd[2:])
        reject("multiple configurations need explicit selection", *dual, code="arguments")
        check(run(*dual, "--config", "debug")["configuration"] == "Debug", "profile selection")
        reject("unknown configuration", *cmd, "--config", "Debug", code="arguments")
        reject("missing prefix", *cmd[:-2], code="arguments")
        reject("install flags are scoped", "diff", out, "--candidate-prefix", right, code="arguments")
        reject("unrelated execution flags", *cmd, "--allow-build", code="arguments")
        reject("no build-tree execution", *cmd, "--from-build", base, code="arguments")
        reject("reject repeated directory", *cmd[:-1], left)
        reject("reject nested directories", *cmd[:-1], left / "bin")
        reject("reject absent directory", *cmd[:-1], base / "missing")
        bad = base / "unsafe.txt"
        for label, data in [
            ("absolute escape", (base / "outside").as_posix().encode()),
            ("lookalike directory", (base / (right.name + "2") / "bin").as_posix().encode()),
            ("relative escape", b"include/../../private"),
            ("relative component", b"include/./tool.h"),
            ("empty component", b"include//tool.h"),
            ("duplicate path", b"include/tool.h\ninclude/tool.h"),
            ("empty line", b"first\n\nlast"), ("embedded NUL", b"bin/a\x00b"),
            ("inline command", b"value; echo unsafe"),
            ("invalid UTF-8", b"include/valid-\xffbroken.h"),
            ("unexpected drive or stream", b"include/tool.h:stream"),
            ("UNC path", b"//remote/share/tool.h"),
            ("oversized list", b"x" * (8 * 1024 * 1024 + 1)),
        ]:
            bad.write_bytes(data)
            failure = reject("reject " + label, *cmd, "--candidate-manifest", bad)
            if label == "invalid UTF-8":
                check("invalid byte offset 6" in failure["error"]["message"],
                      "Core UTF-8 checker reports the component-relative byte offset", failure)
                evidence = failure.get("migration", {})
                expected = {"schema": "cx.migration.path-encoding/1", "encoding": "UTF-8",
                            "byteOffset": 6, "offsetUnit": "byte", "offsetBase": 0,
                            "offsetScope": "path-component"}
                check(all(evidence.get(key) == value for key, value in expected.items())
                      and type(evidence.get("byteOffset")) is int
                      and type(evidence.get("offsetBase")) is int,
                      "UTF-8 byte position is typed evidence without parsing the message", failure)

        original_case = right / "include/tool.h"
        changed_case = right / "include/TOOL.H"
        original_case.rename(changed_case)
        win = os.name == "nt"
        casing = audit(*lists, expect="match" if win else "different")
        check(casing["caseSensitive"] == casing["executeBitsChecked"] == (not win)
              and casing["counts"]["missing"] == (0 if win else 1), "host file name rules")
        changed_case.rename(original_case)
        if win:
            upper = run("install-check", str(out).upper(), "--reference-prefix", str(left).upper(),
                        "--candidate-prefix", str(right).upper(), *lists)
            check(upper["status"] == "match" and upper["plan"] == plan["plan"],
                  "Windows candidate and prefix path casing")
            bad.write_bytes(content + b"INCLUDE/TOOL.H\r\n")
            reject("Windows case aliases", *cmd, "--candidate-manifest", bad)
            bad.write_bytes(b"include\\NUL.txt")
            reject("Windows device name", *cmd, "--candidate-manifest", bad)
            relative.write_bytes(content.replace(b"/", b"\\"))
            check(audit(*lists)["status"] == "match", "native Windows path separators")
            relative.write_bytes(content)
        else:
            current = (right / "bin" / name)
            mode = stat.S_IMODE(current.stat().st_mode)
            current.chmod(mode ^ stat.S_IXUSR)
            check(by_path(audit(*lists, expect="different"))["bin/" + name]["issues"] ==
                  ["execute-bits"], "Unix execute permission difference")
            current.chmod(mode)
            os.mkfifo(right / "special")
            check(by_path(audit(expect="incomplete"))["special"]["candidate"]["unsupported"] ==
                  "special-file", "FIFO is never read")
            (right / "special").unlink()
            link = base / "linked-manifest"
            link.symlink_to(relative)
            reject("reject symlink manifest", *cmd, "--candidate-manifest", link)
            file_link = right / "header-link"
            file_link.symlink_to(source / "tool.h")
            check(by_path(audit(expect="incomplete"))["header-link"]["candidate"]["unsupported"]
                  == "link", "file link is never followed")
            file_link.unlink()
        unsafe = right / "linked-dir"
        if win:
            import _winapi
            _winapi.CreateJunction(str(source), str(unsafe))
        else:
            unsafe.symlink_to(source, target_is_directory=True)
        try:
            linked = audit(expect="incomplete")
            check(linked["counts"]["uncovered"] == 1 and
                  by_path(linked)["linked-dir"]["candidate"]["unsupported"] == "link" and
                  len(linked["files"]) == len(paths) + 1, "no traversal into directory links")
            reject("linked prefix", *cmd[:-1], unsafe)
            reject("linked manifest ancestor", *cmd, "--candidate-manifest", unsafe / "tool.h")
        finally:
            if win:
                unsafe.rmdir()
            else:
                unsafe.unlink()
        link = right / "hard"
        os.link(source / "tool.h", link)
        check(by_path(audit(expect="incomplete"))["hard"]["candidate"]["unsupported"] ==
              "hard-link", "hard link remains uncovered")
        link.unlink()
        help_text = subprocess.run([cx, "migrate", "--help"], cwd=source, env=dict(env, PATH=str(empty)),
                                   check=True, capture_output=True, timeout=45).stdout.decode("utf8")
        check(all(x in help_text for x in ("install-check", "--reference-prefix", "--candidate-prefix",
                                           "--reference-manifest", "--candidate-manifest")),
              "help advertises the command and all four stage inputs")
        plain = subprocess.run([cx, "migrate", *map(str, cmd)], cwd=source, env=dict(env, PATH=str(empty)),
                               check=True, capture_output=True, timeout=45).stdout.decode("utf8")
        check("match" in plain and f"{len(paths)} identical" in plain and "ABI" in plain,
              "plain output gives counts and scope")
        write(left / "include/Échantillon.h", "non-ASCII name")
        write(right / "include/échantillon.h", "non-ASCII name")
        case_report = audit(expect="match" if win else "different")
        check(case_report["counts"]["identical"] == len(paths) + int(win), "Unicode file name rules")
        (left / "include/Échantillon.h").unlink()
        (right / "include/échantillon.h").unlink()
        relative.write_bytes(content + b"".join(f"share/absent-{i:04d}\n".encode()
                                                 for i in range(2005)))
        many = audit(*lists, expect="different")
        check(many["counts"]["absent"] == 2005 and many["omitted"] == len(paths) + 5 and
              len(many["files"]) == 2000 and all(x["status"] == "absent" for x in many["files"]),
              "bounded details prioritize mismatches without truncating totals")
        relative.write_bytes(content)
        manifest = out / "cx.toml"
        old = manifest.read_bytes()
        manifest.write_bytes(old + b"\n")
        reject("reject modified candidate", *cmd, code="migration")
        manifest.write_bytes(old)
        content_before = project.read_bytes()
        project.write_bytes(content_before + b"\n")
        reject("stale source", *cmd, code="migration")
        project.write_bytes(content_before)
        assert audit()["status"] == "match"
        check(not marker.exists() and saved == evidence.read_bytes(),
              "no config execution or replacement of the verification receipt")
        # These inputs are interpreted with an empty tool path as well.
        graph = base / "ninja"
        write(graph / "build.ninja", f"""rule cc
  command = gcc -std=c11 -c $in -o $out
rule ld
  command = gcc $in -o $out
build hello.o: cc ../source/main.c
build {name}: ld hello.o
default {name}
""")
        write(source / "xmake.lua", """target("hello")
    set_kind("binary")
    add_files("main.c")
target_end()
""")
        for language, options in [("ninja", ("--from-build", graph)), ("xmake", ())]:
            ported = base / ("ported " + language)
            run(language, "--config", "Release", *options, "--out", ported)
            args_stage = ("install-check", ported, *cmd[2:], *lists)
            if options:
                reject("separate Ninja graph identity required", *args_stage, code="migration")
            other = run(*args_stage, *options)
            check(other["status"] == "match" and other["counts"] == report["counts"] and
                  not other["products"]["outputs"][0]["installHint"],
                  language + " inventory independent of CMake target hints")
        check(digest(cx) == cx_digest, "CX executable identity unchanged during the test")
        if cxc:
            check(digest(cxc) == cxc_digest, "supplied CXC identity unchanged during the test")
        result = {"format": "cx-install-check-test/1", "checks": checks, "commands": count,
                  "cxSha256": cx_digest, "cxcSha256": cxc_digest,
                  "realCMakeInstall": args.generate, "platform": os.name,
                  "matched": report["counts"]["identical"], "mismatch": mismatch["counts"],
                  "categories": report["categories"], "candidateDigest": product["status"]}
        if args.out:
            write(args.out, json.dumps(result, indent=2) + "\n")
        print(f"Passed {len(checks)} install checks over {count} migration commands. "
              f"Installed {len(paths)} files. CMake producer {args.generate}.")


if __name__ == "__main__":
    main()
