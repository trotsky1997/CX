#!/usr/bin/env python3
"""Integration tests for the Linux and Windows cx executables. All projects are disposable."""

from __future__ import annotations
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

WINDOWS = os.name == "nt"
HOST = "windows-x64-gnu" if WINDOWS else "linux-x64"
SOURCE = Path(__file__).resolve().parents[1]
CX = Path(sys.argv.pop(1)).resolve() if len(sys.argv) > 1 else SOURCE / ("bin/cx.exe" if WINDOWS else "bin/cx")
TESTS = Path(sys.argv.pop(1)).absolute() if len(sys.argv) > 1 else Path(tempfile.gettempdir())
TESTS.mkdir(parents=True, exist_ok=True)
if not CX.is_file():
    raise SystemExit(f"No executable at {CX}")


class LinuxTests(unittest.TestCase):
    maxDiff = 1000

    def setUp(self):
        arena = tempfile.TemporaryDirectory(dir=TESTS, prefix=f"CX {sys.platform} 测试 ")
        self.addCleanup(arena.cleanup)
        self.arena = Path(arena.name)
        self.cwd = self.arena / "project"
        self.cwd.mkdir()
        self.env = dict(os.environ)
        for var in list(self.env):
            if var.startswith("CX_"):
                self.env.pop(var, None)
        self.env.update(
            NO_COLOR="1", CX_SDK_STORE=str(self.arena / "toolchains"), PYTHONDONTWRITEBYTECODE="1"
        )

    def cmd(self, *args, status=0, stdin=None, env=None, cwd=None, tool=CX):
        line = [str(tool), *map(str, args)]
        result = subprocess.run(
            line,
            cwd=cwd or self.cwd,
            env={**self.env, **(env or {})},
            input=stdin,
            capture_output=True,
            text=True,
            timeout=240,
            errors="replace",
        )
        diagnostic = (
            f"\n{line!r} in {cwd or self.cwd}\nexit {result.returncode}\n"
            + result.stdout[-3000:]
            + "\n"
            + result.stderr[-3800:]
        )
        if status is None:
            self.assertGreater(result.returncode, 0, diagnostic)
        else:
            self.assertEqual(result.returncode, status, diagnostic)
        return result

    def helper(self, script):
        """Run a Python fixture directly, with Windows argv and exit status intact."""
        if not WINDOWS:
            script.chmod(0o755)
            return script
        body = script.read_text().replace("os.execvp('g++',['g++',*args])",
            "import subprocess\nraise SystemExit(subprocess.call(['g++',*args]))")
        script.write_text(body, encoding="utf-8", newline="\n")
        program = script.with_suffix(".exe")
        source = script.with_suffix(".cpp")
        source.write_text(r'''
#include <windows.h>
#include <string>
int wmain(int argc, wchar_t** argv) {
    std::wstring cmd = L"\"@PYTHON@\" \"@SCRIPT@\"";
    for(int i=1;i<argc;++i){
        cmd += L" \"";
        size_t n=0;
        for(wchar_t ch: std::wstring(argv[i])){
            if(ch==L'\\'){++n; continue;}
            cmd.append(ch==L'"'?2*n+1:n,L'\\');
            cmd+=ch;
            n=0;
        }
        cmd.append(2*n,L'\\');
        cmd+=L'"';
    }
    STARTUPINFOW info{sizeof(info)};
    PROCESS_INFORMATION p{};
    if(!CreateProcessW(nullptr,cmd.data(),nullptr,nullptr,TRUE,0,nullptr,nullptr,&info,&p))return 125;
    CloseHandle(p.hThread);
    WaitForSingleObject(p.hProcess,INFINITE);
    DWORD status=125;
    GetExitCodeProcess(p.hProcess,&status);
    CloseHandle(p.hProcess);
    return int(status);
}
'''.replace("@PYTHON@", Path(sys.executable).as_posix()).replace("@SCRIPT@", script.as_posix()),
            encoding="utf-8")
        self.cmd("-std=c++23","-municode","-static",source,"-o",program,tool="g++")
        return program

    def data(self, *args, **kw):
        out = self.cmd(*args, "--json", **kw)
        try:
            return json.loads(out.stdout)
        except ValueError:
            self.fail(str(args) + " did not emit JSON\n" + out.stdout[-700:] + out.stderr[-700:])

    def save(self, name, text):
        file = self.cwd / name
        file.parent.mkdir(parents=True, exist_ok=True)
        file.write_text(text, encoding="utf-8", newline="\n")
        return file

    def aurora(self):
        shutil.copytree(
            SOURCE / "examples/aurora",
            self.cwd,
            dirs_exist_ok=True,
            ignore=shutil.ignore_patterns(".cx", "cx.lock"),
        )

    def test_01_cli_and_projects(self):
        self.assertIn("cx ", self.cmd("--version").stdout)
        self.assertTrue(self.data("doctor")["cpp23"])
        self.assertEqual(self.cmd("tool", "eval", "21 * 2").stdout.strip(), "42")
        self.cmd("new", "my_app")
        self.cmd("new", "my_app", status=None)
        self.cwd /= "my_app"
        self.assertIn("my_app", self.cmd("run").stdout)
        self.save("src/main.cpp", 'int main(int n,char** v){\n'
                  '  [[cx::unsafe("pointer_arithmetic")]] {\n'
                  '    // SAFETY: argc == 3 implies a valid NUL-terminated argument at index 1.\n'
                  '    return n==3 && v[1][0]==45 ? 13 : 9;\n  }\n}\n')
        self.cmd("run", "--", "--option", "spaced argument", status=13)
        self.cmd("dev", "watch", "run", "--once", "--", "--option", "a b", status=13)
        before = (self.cwd / "cx.toml").read_bytes()
        self.cmd("init", "different", status=None)
        self.assertEqual((self.cwd / "cx.toml").read_bytes(), before)
        self.save("src/main.cpp", "this is invalid;\n")
        self.cmd("run", status=1)
        self.assertIn("lifetime", self.cmd("inspect", "explain", "-Wdangling").stdout.lower())

    def test_02_standalone_std(self):
        self.save("hi there.cpp", 'import std;\nint main(){std::println("{} world", "hello");}\n')
        for family in ["gcc", "clang"]:
            with self.subTest(family=family):
                r = self.cmd("run", "hi there.cpp", "--compiler", family)
                self.assertEqual(r.stdout.strip(), "hello world")
        self.assertFalse((self.cwd / "cx.toml").exists())

    def test_03_modules_cache_and_recovery(self):
        self.cmd("init", "parts")
        self.save("src/detail.cppm", "export module m:detail;\nexport int value(){return 7;}\n")
        self.save("src/m.cppm", "export module m;\nexport import :detail;\n")
        self.save("src/main.cpp", "import m;\nint main(){return value()==7?0:1;}\n")
        for family in ["gcc", "clang"]:
            params = ["--compiler", family]
            self.cmd("run", *params)
            warm = self.data("build", *params, "--save", family)
            self.assertEqual(warm["compiled"], 0)
            self.assertEqual(warm["timings"]["scanHits"], 3)
            bad = Path(warm["units"][-1]["object"])
            original = bad.read_bytes()
            bad.write_bytes(b"corrupt")
            self.cmd("build", *params)
            self.assertEqual(bad.read_bytes(), original)
            self.save("src/main.cpp", "import m;\nint main(){return value()==7?0:2;}\n")
            delta = self.data("inspect", "diff", *params, "--since", family)
            self.assertEqual(len(delta["units"]), 1)
            self.assertIn("main.cpp", delta["units"][0]["id"])
            self.save("src/main.cpp", "import m;\nint main(){return value()==7?0:1;}\n")
            self.assertEqual(self.data("build", *params)["compiled"], 0)
        self.save("src/b.cppm", "export module b;\nimport a;\n")
        self.save("src/a.cppm", "export module a;\nimport b;\n")
        self.assertIn("cycle", self.cmd("check", status=1).stderr)

    def test_04_headers_and_negative_lookups(self):
        self.save(
            "cx.toml",
            """[package]
name = "lookup"
version = "0.1.0"
[native]
kind = "app"
sources = ["src/a.cpp","src/b.cpp","src/c.cpp"]
common = {includes = ["first","late"]}
""",
        )
        (self.cwd / "first").mkdir()
        self.save("late/item.hpp", "#define ITEM 1\n")
        self.save(
            "src/a.cpp",
            '#include <cstdio>\n#include <vector>\n#include <item.hpp>\nint extra();int other();\nint main(){std::printf("%d\\n",ITEM+extra()+other());}\n',
        )
        self.save(
            "src/b.cpp",
            '#if __has_include("optional.flag")\nint extra(){return 8;}\n#else\nint extra(){return 0;}\n#endif\n',
        )
        self.save("src/c.cpp", "int other(){return 2;}\n")
        self.assertEqual(self.cmd("run").stdout.strip(), "3")
        self.save("build.log", "unrelated")
        self.assertEqual(self.data("build")["compiled"], 0)
        early = self.save("first/item.hpp", "#define ITEM 4\n")
        self.assertEqual(self.data("build")["compiled"], 1)
        self.assertEqual(self.cmd("run").stdout.strip(), "6")
        flag = self.save("src/optional.flag", "")
        self.assertEqual(self.data("build")["compiled"], 1)
        self.assertEqual(self.cmd("run").stdout.strip(), "14")
        flag.unlink()
        early.unlink()
        self.assertEqual(self.cmd("run").stdout.strip(), "3")
        self.assertEqual(self.cmd("run", "--rebuild").stdout.strip(), "3")
        self.save("src/c.cpp", "int other(){return __TIME__[0]?2:4;}\n")
        self.cmd("build")
        self.assertGreaterEqual(self.data("build")["compiled"], 1)

    def test_05_scope_and_generator(self):
        self.aurora()
        self.assertIn("permission", self.cmd("build", status=1).stderr)
        self.cmd("build", "--allow-tools")
        again = self.cmd("build", "--allow-tools")
        self.assertIn("Reusing", again.stderr)
        self.assertIn("0 compiled", again.stderr)
        (self.cwd / "apps/viewer/assets/ramp.txt").write_text(" a..oo##\n")
        self.assertIn("Generate", self.cmd("build", "--allow-tools").stderr)
        self.cmd("build", "--allow-tools", "--locked", "--offline")
        self.assertTrue(self.data("inspect", "query", "affected", "aurora.image", "--workspace", "--allow-tools"))
        self.assertTrue(self.data("inspect", "query", "importers", "aurora.model", "--workspace", "--allow-tools"))
        self.assertIn("0 compiled", self.cmd("build", "--allow-tools").stderr)
        self.cmd("build", "-p", "image")
        self.save(
            "packages/image/src/internal.cppm",
            "export module aurora.secret;\nexport int secret(){return 1;}\n",
        )
        self.save("apps/thumb/src/main.cpp", "import aurora.secret;\nint main(){return secret();}\n")
        self.assertIn("private", self.cmd("build", "-p", "thumb", status=1).stderr)

    def test_06_features_and_workspace_rules(self):
        self.cmd("init", "colors", "--lib")
        self.save(
            "cx.features.toml", "[features]\npixel = false\n[feature.pixel.diagnostics]\nstrict = true\n"
        )
        self.assertTrue(
            self.data("project", "plan", "--feature", "pixel")["packages"]["colors"]["config"]["diagnostics"]["strict"]
        )
        self.cmd("project", "config", "--feature", "typo", status=1)
        self.cmd("add", "--dev", "aurora-image")
        self.assertEqual(len(self.data("build")["units"]), 1)
        self.save("tests/use.cpp", "import aurora.image;\nint main(){return 0;}\n")
        self.assertEqual(self.data("test", "--offline", "--locked")["passed"], 2)
        bad = self.save("src/private.cpp", "import aurora.image;\n")
        self.assertIn("direct dependency", self.cmd("test", status=1).stderr)
        bad.unlink()
        self.cmd("remove", "aurora-image")
        self.cmd("add", "--private", "aurora-image")
        self.save("src/lib.cppm", "export module pkg_colors;\nexport import aurora.image;\n")
        self.assertIn("private", self.cmd("build", status=1).stderr)
        self.save("cx.typo.toml", 'unrecognized = "oops"\n')
        self.assertIn("toml", self.cmd("project", "plan", status=1).stderr)

    def test_07_offline_lock_integrity(self):
        self.cmd("init", "music", "--lib")
        self.cmd("add", "aurora-image")
        bundle = self.arena / "offline bundle"
        self.cmd("pkg", "fetch", "--out", bundle, "--locked")
        original = self.cwd
        self.cwd = self.arena / "second checkout"
        shutil.copytree(original, self.cwd, ignore=shutil.ignore_patterns(".cx"))
        missing = str(self.arena / "not available")
        self.env.update(CX_INDEX=missing, CX_SOURCE_ROOT=missing)
        before = (self.cwd / "cx.lock").read_bytes()
        self.assertIn("offline", self.cmd("build", "--locked", "--offline", status=1).stderr)
        file = next((bundle / "store").glob("*/src/*.cppm"))
        code = file.read_bytes()
        file.write_bytes(code + b" // invalid\n")
        self.cmd("pkg", "fetch", "--from", bundle, status=1)
        file.write_bytes(code)
        self.cmd("pkg", "fetch", "--from", bundle)
        self.cmd("build", "--locked", "--offline")
        self.assertEqual(before, (self.cwd / "cx.lock").read_bytes())
        packed = self.data(
            "pkg", "pack", "--run-consumer", "--locked", "--offline", "--out", self.arena / "delivery"
        )
        self.assertEqual(packed["downstream"]["execution"], "passed")
        self.assertIn("sbom.json", packed["files"])
        archive = Path(packed["archive"]["path"])
        self.assertEqual(hashlib.sha256(archive.read_bytes()).hexdigest(), packed["archive"]["sha256"])
        bad = next((self.cwd / ".cx/store").glob("*/src/*.cppm"))
        bad.write_text("export module bad;\n")
        self.assertIn("integrity", self.cmd("build", "--locked", "--offline", status=1).stderr)

    def test_08_registry_mappings(self):
        self.cmd("init", "formatting")
        self.save("src/main.cpp", 'import fmt;\nint main(){fmt::print("{:04}\\n",42);}\n')
        for name in ["bcr", "xmake", "vcpkg"]:
            with self.subTest(registry=name):
                self.cmd("add", f"{name}:fmt@12.2.1")
                self.assertIn(f"{name}:fmt@12.2.1", (self.cwd / "cx.lock").read_text())
                self.assertEqual(
                    self.cmd(
                        "run", "--offline", "--locked", env={"CX_INDEX": str(self.arena / "absent")}
                    ).stdout.strip(),
                    "0042",
                )
                self.cmd("remove", "fmt")
        self.cmd("add", "bcr:unknown@1.0.0", "--offline", status=1)
        self.assertNotIn("unknown", (self.cwd / "cx.toml").read_text())

    def test_09_solver_and_withdrawal(self):
        # aaa@1.1.0 sorts ahead of aaa@1.0.0, but zzz depends on the older exact release.
        registry = self.arena / "index"
        self.env["CX_INDEX"] = str(registry)

        def release(name, ver, checkout, depends=""):
            self.cwd = registry / "sources" / checkout
            self.cwd.mkdir(parents=True)
            self.save(
                "cx.toml",
                f'[package]\nname = "{name}"\nversion = "{ver}"\nexports = ["{name}"]\n' + depends,
            )
            self.save(
                "src/lib.cppm",
                f"export module {name};\nexport int {name}_v(){{return {int(ver.split('.')[1])};}}\n",
            )
            self.cmd("registry", "index", "add", "--owner", "demo", "--project", checkout, "--index-dir", registry)

        release("aaa", "1.0.0", "old")
        release("aaa", "1.1.0", "new")
        release("zzz", "1.0.0", "constraint", '[dependencies]\naaa = "1.0.0"\n')
        self.cwd = self.arena / "project"
        self.save(
            "cx.toml",
            '[package]\nname = "client"\nversion = "1.0.0"\n[dependencies]\naaa = "^1.0.0"\nzzz = "1.0.0"\n',
        )
        self.save("src/main.cpp", "import aaa;\nint main(){return aaa_v();}\n")
        self.assertEqual(self.data("project", "plan")["packages"]["cx-index:aaa"]["config"]["version"], "1.0.0")
        self.cmd("run")
        self.cmd(
            "registry", "index",
            "yank",
            "aaa@1.0.0",
            "--reason",
            "upstream notice",
            "--owner",
            "demo",
            "--index-dir",
            registry,
        )
        self.cmd("run", "--locked", "--offline")
        self.cmd("update", status=1)
        self.cmd("run", "--locked", "--offline")
        self.save(
            "cx.toml", '[package]\nname = "client"\nversion = "1.0.0"\n[dependencies]\naaa = "^1.0.0"\n'
        )
        self.cmd("update", "aaa")
        self.assertEqual(self.data("project", "plan")["packages"]["cx-index:aaa"]["config"]["version"], "1.1.0")

    def test_10_replay_and_budget(self):
        self.aurora()
        expr = "aurora::shrink2({255,0,0,255},{0,0,255,0})"
        evidence = self.data(
            "evidence", "scenario",
            "pin",
            "red",
            expr,
            "-p",
            "image",
            "--evaluation",
            "both",
            "--expect",
            "[255,0,0,128]",
        )
        self.assertTrue(evidence["constantMatchesRuntime"])
        self.assertEqual(self.data("evidence", "scenario", "replay", "red")["actual"], [255, 0, 0, 128])
        self.assertFalse(self.data("evidence", "scenario", "compare", "red")["actual"]["changed"])
        self.cmd("evidence", "scenario", "replay", "red", "--expect", "0", status=1)
        example = self.arena / "sample.json"
        self.cmd("evidence", "scenario", "export", "red", "--out", example)
        self.assertNotIn("actual", json.loads(example.read_text()))
        self.cmd(
            "evidence", "scenario",
            "derive",
            "close",
            "--from",
            "red",
            "--reason",
            "allow rounding",
            "--tolerance",
            "1",
            "--expect",
            "[255,0,0,127]",
        )
        self.cmd("evidence", "scenario", "forget", "red")
        self.cmd("evidence", "scenario", "import", example)
        self.cmd("evidence", "scenario", "replay", "red")
        results = self.data("test", "-p", "image", "--save", "baseline")
        self.assertEqual(results["passed"], 6)
        memory = results["cases"]["image/thumbnail/sample"]["observation"]
        self.assertEqual(memory["remainingBytes"], 0)
        self.assertEqual(memory["allocationCount"], 1)
        self.assertEqual(memory["peakExtraBytes"], 4096)
        self.assertEqual(self.data("test", "-p", "image", "--affected")["skipped"], 6)
        self.assertFalse(self.data("evidence", "compare", "baseline", "-p", "image")["changes"])
        target = next(
            p for p in (self.cwd / "packages/image").glob("*.toml") if "peak-extra-bytes" in p.read_text()
        )
        target.write_text(target.read_text().replace("16_777_216", "1"))
        self.assertIn(
            "peakExtraBytes", self.cmd("test", "-p", "image", "--filter", "thumbnail", status=1).stderr
        )
        self.save("packages/image/tests/thumbnail.cpp", "int main(){return 0;}\n")
        self.assertIn(
            "lacks measured", self.cmd("test", "-p", "image", "--filter", "thumbnail", status=1).stderr
        )

    def test_11_frozen_candidates(self):
        self.cmd("init", "logic", "--lib")
        self.cmd("evidence", "change", "save", "main")
        self.cmd("evidence", "change", "save", "main", status=1)
        file = "src/lib.cppm"
        current = (self.cwd / file).read_text()
        other = self.arena / "candidate"
        shutil.copytree(self.cwd, other, ignore=shutil.ignore_patterns(".cx"))
        (other / "tests/answer.cpp").write_text("int main(){}\n")
        (other / file).write_text(current.replace("42", "0"))
        overlay = self.arena / "patch.json"
        overlay.write_text(json.dumps({file: current + "// revised\n"}))
        report = self.arena / "compare.html"
        results = self.data(
            "evidence", "compare", "main", "--candidate", other, "--overlay", overlay, "--out", report, status=1
        )
        self.assertEqual([v["status"] for v in results["candidates"]], ["rejected", "eligible"])
        self.assertEqual(results["candidates"][0]["protected"], ["tests/answer.cpp"])
        self.assertTrue(report.read_text().startswith("<!doctype html>"))
        self.assertEqual((self.cwd / file).read_text(), current)
        self.cmd("evidence", "change", "apply", "main", "--candidate", other, status=1)
        self.assertTrue(self.data("evidence", "change", "apply", "main", "--overlay", overlay, "--semantic")["applied"])
        self.assertIn("revised", (self.cwd / file).read_text())
        self.cmd("evidence", "change", "apply", "main", "--overlay", overlay, status=1)
        overlay.write_text(json.dumps({"../outside.cpp": "escaped"}))
        self.cmd("evidence", "change", "compare", "main", "--overlay", overlay, status=1)
        self.assertFalse((self.arena / "outside.cpp").exists())

    def test_12_semantic_index_and_services(self):
        self.cmd("init", "reader")
        main = self.save("src/main.cpp", "int choose(long n){return n;}\nint main(){return choose(0);}\n")
        old = self.data("inspect", "ast", "--save", "api")
        self.assertTrue(any(c["qualified"] == "choose" for c in old["calls"]))
        self.assertGreater(self.data("inspect", "ast")["index"]["reused"], 0)
        self.assertEqual(len(self.data("inspect", "query", "calls", "choose")), 1)
        self.assertTrue(self.data("inspect", "query", "symbol", "choose"))
        main.write_text(
            "int choose(long n){return n;}\nint choose(int n){return n;}\nint main(){return choose(0);}\n"
        )
        changes = self.data("inspect", "diff", "--semantic", "--since", "api")
        self.assertTrue(any(x["kind"] == "calls" and x["status"] == "changed" for x in changes))
        query = {"kind": "calls", "name": "choose"}
        main.write_text(main.read_text() + "// unsaved relative to cache\n")

        def talk(tool, requests):
            messages = [
                json.dumps({"jsonrpc": "2.0", "id": i, "method": m, "params": p})
                for i, (m, p) in enumerate(requests)
            ]
            output = self.cmd(tool, stdin="\n".join(messages) + "\n")
            return list(map(json.loads, output.stdout.splitlines()))

        r = talk("serve", [("cx/v1/query", query), ("cx/v1/graph", {}), ("cx/v1/publish", {})])
        self.assertEqual(r[0]["result"]["freshness"]["status"], "stale")
        self.assertEqual(r[1]["result"]["freshness"]["status"], "stale")
        self.assertIn("error", r[2])
        m = talk(
            "mcp",
            [
                ("initialize", {}),
                ("tools/list", {}),
                ("tools/call", {"name": "cx_query", "arguments": query}),
                ("tools/call", {"name": "cx_run"}),
            ],
        )
        self.assertIn("tools", m[1]["result"])
        self.assertEqual(m[2]["result"]["structuredContent"]["freshness"]["status"], "stale")
        self.assertIn("error", m[-1])
        self.assertIn("choose", self.cmd("inspect", "preprocess", "src/main.cpp", "--compiler", "clang").stdout)

    def test_13_ast_edits_are_transactional(self):
        self.cmd("init", "rules")
        main = self.save("src/main.cpp", "int twice(int v){return v+v;}\nint main(){return twice(0);}\n")
        pattern = ["ast", "twice($A)", "src", "--symbol", "twice", "-r", "twice($A + 0)"]
        original = main.read_bytes()
        preview = self.data(*pattern)
        self.assertEqual(len(preview["matches"]), 1)
        self.assertIn("twice(0 + 0)", preview["patch"])
        self.assertEqual(main.read_bytes(), original)
        self.assertTrue(self.data(*pattern, "--apply")["applied"])
        self.cmd("run")
        self.save("tests/failure.cpp", "int main(){return 8;}\n")
        before = main.read_bytes()
        self.cmd(*pattern, "--apply", status=1)
        self.assertEqual(main.read_bytes(), before)
        self.cmd("inspect", "search", "twice($A)", "../", status=1)

    def test_14_docs_lint_and_coverage(self):
        self.aurora()
        docs = self.arena / "offline docs"
        self.cmd("doc", "--test", "-p", "image", "--out", docs)
        doc = json.loads((docs / "api.json").read_text())
        self.assertGreaterEqual(doc["passed"], 3)
        self.assertTrue(any(s["qualified"] == "aurora::shrink2" for s in doc["symbols"]))
        self.assertIn("shrink2", (docs / "index.html").read_text())
        self.assertTrue((docs / "README.md").is_file())
        self.cmd("fmt", "--workspace", "--check")
        self.cmd("lint", "-p", "image")
        self.cmd("fix", "-p", "image", "--preview")
        self.assertTrue(self.data("dev", "coverage", "-p", "image")["lineCounts"])
        self.cmd("dev", "fuzz", "-p", "image", "--seed", "3", "--runs", "12")
        self.cmd("dev", "profile", "-p", "thumb")
        self.assertTrue((self.cwd / ".cx/profile/report.txt").is_file())
        samples = self.data("dev", "bench", "-p", "image", "--warmup", "1", "--repeat", "5", "--save", "steady")
        self.assertTrue(
            all(len(s["samplesMs"]) == 5 and s["p95Ms"] >= s["medianMs"] for s in samples["cases"].values())
        )
        other = self.data("dev", "bench", "-p", "image", "--warmup", "1", "--repeat", "5", "--since", "steady")
        self.assertTrue(other["comparison"])

    def test_15_compiler_diagnostics(self):
        self.cmd("init", "strict", "--lib")
        self.cmd("fmt")
        self.cmd("fmt", "--check")
        self.cmd("test", "--asan", "--ubsan")
        self.assertEqual(self.data("evidence", "verify")["status"], 0)
        self.save(
            "src/lib.cppm", "export module pkg_strict;\nexport int answer(){int unused=1;return 42;}\n"
        )
        report = self.data("inspect", "diagnostics", "--strict", status=1)
        self.assertTrue(report["steps"][0]["diagnostics"])
        self.assertIn("unused", report["steps"][0]["stderr"])
        self.cmd("check", "--strict", status=1)
        self.cmd("fmt", "--check", status=1)
        self.cmd("fmt")
        self.cmd("fmt", "--check")
        self.cmd("test", "--asan", "--tsan", status=1)

    def test_16_cxx26_capabilities(self):
        self.save(
            "cx.toml",
            '[package]\nname = "ann"\nversion = "1.0.0"\n[requires]\nimported-annotations = true\n',
        )
        self.save(
            "src/ann.cppm", "module;\n#include <meta>\nexport module ann;\nexport struct [[=7]] Mark {};\n"
        )
        self.save(
            "src/main.cpp",
            "#include <meta>\nimport ann;\nstatic_assert(std::meta::extract<int>(std::meta::annotations_of(^^Mark)[0])==7);\nint main(){}\n",
        )
        probe = self.data("toolchain", "capabilities")
        self.assertTrue(
            any(p["feature"] == "importedAnnotations" and p["required"] for p in probe["probes"])
        )
        if probe["requiredSatisfied"]:
            self.cmd("run")
        else:
            self.assertIn("capability", self.cmd("run", status=1).stderr)
        self.save("cx.policy.toml", '[requires]\nproposals = ["P4380R1"]\n')
        self.assertIn("P4380R1", self.cmd("build", status=1).stderr)
        self.save("cx.policy.toml", "[package]\ncpp = 23\n")
        self.assertIn("toml", self.cmd("project", "plan", status=1).stderr)

    @unittest.skipUnless(shutil.which("cmake") and shutil.which("ninja"), "CMake and Ninja fixture")
    def test_17_cmake_lifecycle(self):
        origin = self.arena / "observed"
        self.cmd(SOURCE / "examples/cmake-aurora/observe.py", origin, tool=sys.executable)
        self.cwd = origin / "source"
        configuration = ["--from-build", "../out/dev", "--from-build", "../out/prod"]
        pristine = (self.cwd / "CMakeLists.txt").read_bytes()
        candidate = self.arena / "proposed"
        plan = self.data(
            "migrate", "cmake", *configuration, "--out", candidate, "--version-of-project", "1.2.0"
        )
        self.assertFalse((self.cwd / "cx.toml").exists())
        self.cmd("migrate", "diff", candidate)
        self.cmd(
            "migrate", "verify", candidate, *configuration, "--allow-build", "--allow-tests", "-j", "4"
        )
        self.cmd("migrate", "apply", candidate, "--plan", "0" * 64, status=1)
        self.cmd("migrate", "apply", candidate, "--plan", plan["plan"])
        self.assertEqual(self.cmd("run", "-p", "thumb").stdout.strip(), "128")
        self.cmd("test", "--workspace")
        self.cmd("migrate", "rollback", plan["plan"])
        self.assertEqual(pristine, (self.cwd / "CMakeLists.txt").read_bytes())
        self.assertFalse((self.cwd / "cx.toml").exists())

    def test_18_cache_exchange_and_integrity(self):
        self.save(
            "cx.toml",
            """[package]
name = "switches"
version = "0.1.0"
[native]
kind = "app"
sources = ["src/a.cpp","src/b.cpp"]
common = {includes = ["include"]}
""",
        )
        self.save("include/item.hpp", "#define VALUE 23\n")
        self.save("src/a.cpp", "#include <item.hpp>\nint value(){return VALUE;}\n")
        self.save("src/b.cpp", "int value(); int main(){return value()!=23;}\n")
        built = self.data("build")
        digest = hashlib.sha256(Path(built["units"][0]["object"]).read_bytes()).hexdigest()
        lock = (self.cwd / "cx.lock").read_bytes()
        self.assertEqual(self.data("cache", "verify")["actions"], 3)
        dest = self.arena / "objects"
        result = self.data("cache", "export", "--out", dest)
        sha = result["sha256"]
        self.assertEqual(sha, hashlib.sha256((dest / "cache.json").read_bytes()).hexdigest())
        self.cmd("clean")
        self.cmd("cache", "clear")
        self.cmd("cache", "import", "--from", dest, "--sha256", "0" * 64, status=1)
        self.assertEqual(self.data("cache", "stats")["actions"], 0)
        self.cmd("cache", "import", "--from", dest, "--sha256", sha)
        restored = self.data("build")
        self.assertEqual(restored["compiled"], 0)
        self.assertEqual(restored["linkStatus"]["switches"], "restored")
        one = self.cwd / ".cx/objects" / digest[:2] / digest[2:]
        one.write_bytes(b"incomplete")
        self.assertEqual(len(self.data("cache", "verify", status=1)["invalid"]), 1)
        self.cmd("cache", "verify", "--repair")
        self.cmd("clean")
        self.assertEqual(self.data("build")["compiled"], 1)
        self.assertEqual((self.cwd / "cx.lock").read_bytes(), lock)
        self.cmd("run")
        self.cmd("cache", "verify")
        protected = self.save("private/personal.txt", "keep\n")
        link = self.cwd / ".cx/generated"
        link.symlink_to(protected.parent, target_is_directory=True)
        self.cmd("clean", status=1)
        self.assertEqual(protected.read_text(), "keep\n")

    def test_19_prefixes_and_compile_trace(self):
        self.save(
            "cx.toml",
            """[package]
name = "prefixes"
version = "0.1.0"
[native]
kind = "app"
sources = ["src/a.cpp","src/b.cpp","src/c.cpp"]
[[native.precompile]]
headers = ["config/input.hpp"]
sources = ["src/a.cpp","src/b.cpp"]
""",
        )
        self.save("src/a.cpp", "int config_a(){return OPTION;}\n")
        self.save("src/b.cpp", "int config_b(){return OPTION;}\n")
        self.save("src/c.cpp", "int config_a();int config_b();int main(){return config_a()!=config_b();}\n")
        self.save("config/input.hpp", "#define OPTION 4\n")
        for i, cc in enumerate(("gcc", "clang")):
            compiler = ["--compiler", cc]
            self.assertEqual(self.data("build", *compiler)["compiled"], 3)
            hot = self.data("build", *compiler)
            self.assertTrue(hot["precompiledHeaders"][0]["cached"])
            self.assertEqual(hot["precompiledHeaders"][0]["consumers"], 2)
            self.save("config/input.hpp", f"#define OPTION {i + 10}\n")
            self.assertEqual(self.data("build", *compiler)["compiled"], 2)
            self.cmd("run", *compiler)
            raw = self.arena / (cc + ".trace")
            info = self.data("inspect", "trace", "src/a.cpp", *compiler, "--save", cc, "--out", raw)
            self.assertGreater(info["peakRssBytes"], 0)
            self.assertEqual(info["rawSha256"], hashlib.sha256(raw.read_bytes()).hexdigest())
            again = self.data("inspect", "trace", "src/a.cpp", *compiler, "--since", cc)
            self.assertTrue(again["comparison"]["sameArguments"])
        manifest = self.cwd / "cx.toml"
        manifest.write_text(
            manifest.read_text().replace(
                'sources = ["src/a.cpp","src/b.cpp"]', 'sources = ["src/a.cpp","src/a.cpp"]'
            )
        )
        self.cmd("build", status=1)

    def test_20_constant_and_runtime_steps(self):
        self.aurora()
        expr = (
            "[](bool frozen) { cx::trace<4> log; auto pixel=aurora::shrink2({255,0,0,255},{0,0,255,0}); "
            'log.record("alpha",pixel.a); log.record("path",frozen); return log.finish(pixel); }'
            "(std::is_constant_evaluated())"
        )
        evidence = self.data(
            "evidence", "scenario",
            "pin",
            "step",
            expr,
            "-p",
            "image",
            "--evaluation",
            "both",
            "--expect",
            "[255,0,0,128]",
        )
        self.assertEqual(evidence["stepComparison"]["index"], 2)
        self.assertTrue(evidence["constantMatchesRuntime"])
        step = self.data("evidence", "scenario", "steps", "step", "--at", "2")["steps"]
        self.assertTrue(step["constexpr"]["rows"][0]["value"])
        self.assertFalse(step["runtime"]["rows"][0]["value"])
        self.cmd("evidence", "scenario", "replay", "step")
        self.assertEqual(
            self.data("evidence", "scenario", "compare", "step")["stepComparison"]["runtime"]["status"], "equal"
        )
        self.cmd("evidence", "scenario", "steps", "step", "--at", "3", status=1)

    def test_21_native_toml_and_workspace_lock(self):
        import tomllib

        self.assertIn("$defs", json.loads(self.cmd("project", "schema").stdout))
        self.aurora()
        self.cmd("lock", "--workspace", "--dev")
        frozen = (self.cwd / "cx.lock").read_bytes()
        self.cmd("run", "-p", "viewer", "--allow-tools", "--locked", "--offline")
        self.cmd("test", "-p", "image", "--locked", "--offline", "--sandbox")
        self.assertEqual(frozen, (self.cwd / "cx.lock").read_bytes())
        self.save(
            "apps/thumb/cx.features.toml",
            "[features]\nshow = false\n"
            "[feature.show.diagnostics]\nstrict = true\n"
            f"[target.{HOST}.safety]\nconversions = 'warn'\n",
        )
        v = json.loads(self.cmd("project", "config", "-p", "thumb", "--feature", "show").stdout)
        self.assertTrue(v["diagnostics"]["strict"])
        self.assertEqual(v["safety"]["conversions"], "warn")
        self.cmd("build", "-p", "thumb", "--locked", status=1)
        self.assertEqual(frozen, (self.cwd / "cx.lock").read_bytes())
        self.save("apps/thumb/cx.bad.toml", "[package]\nname = 'other'\n")
        self.assertIn("already declared", self.cmd("project", "config", "-p", "thumb", status=1).stderr)
        self.save("apps/thumb/cx.bad.toml", "[package]\nbad =\n")
        self.assertIn("cx.bad.toml:2:", self.cmd("project", "config", "-p", "thumb", status=1).stderr)
        self.cwd = self.arena / "authoring"
        self.cwd.mkdir()
        self.cmd("init", "authoring", "--lib")
        text = (self.cwd / "cx.toml").read_text()
        manifest = self.save("cx.toml", text + "\n# 自定义注释\n[dependencies]\n# 保留\n")
        self.cmd("add", "bcr:fmt")
        self.assertEqual(tomllib.loads(manifest.read_text())["dependencies"]["fmt"], "12.2.1")
        self.cmd("remove", "fmt")
        self.assertIn("# 保留", manifest.read_text())
        self.assertIn("# 自定义注释", manifest.read_text())
        self.save("cx.toml", "dependencies = {} # user table\n" + text)
        self.cmd("add", "aurora-image")
        self.assertIn("# user table", manifest.read_text())
        self.cmd("remove", "aurora-image")
        self.assertEqual(tomllib.loads(manifest.read_text())["dependencies"], {})

    def test_22_migration_rules(self):
        import tomllib

        fixture = SOURCE / "examples/cmake-aurora"
        origin = self.arena / "original"
        self.cmd(fixture / "observe.py", origin, tool=sys.executable)
        self.cwd = origin / "source"
        configuration = ["--from-build", "../out/dev", "--from-build", "../out/prod"]
        candidate = self.arena / "candidate"
        rules = fixture / "migration.toml"
        plan = self.data("migrate", "cmake", *configuration, "--out", candidate, "--rules", rules)
        self.assertEqual(plan["origins"]["image"]["target"], "aurora_image")
        self.assertEqual(
            tomllib.loads((candidate / "cx.toml").read_text())["workspace"]["default"], "thumb"
        )
        self.assertEqual(
            tomllib.loads((candidate / "cx-members/image/cx.toml").read_text())["package"]["name"],
            "aurora-image",
        )
        self.assertEqual(self.cmd("run", cwd=candidate).stdout.strip(), "128")
        self.cmd("test", "--workspace", cwd=candidate)
        next_candidate = self.arena / "new"
        refresh = self.data("migrate", "refresh", candidate, *configuration, "--out", next_candidate)
        self.assertEqual(plan["rules"], refresh["rules"])
        self.assertEqual(plan["files"], refresh["files"])
        bad = self.save("invalid.toml", '[package.aurora_image]\nalias = "../bad"\n')
        self.cmd("migrate", "cmake", *configuration, "--rules", bad, "--out", self.arena / "bad", status=1)
        self.assertFalse((self.arena / "bad").exists())

    def test_23_stateful_dev(self):
        shutil.copytree(
            SOURCE / "examples/viewport",
            self.cwd,
            dirs_exist_ok=True,
            ignore=shutil.ignore_patterns(".cx", "cx.lock"),
        )
        run = ["dev", "--session", "camera", "--once", "--sandbox"]
        first = self.cmd(*run)
        self.assertIn("x = 16", first.stdout)
        self.assertIn("fresh", first.stderr)
        second = self.cmd(*run)
        self.assertIn("x = 32", second.stdout)
        self.assertIn("restored", second.stderr)
        config = self.cwd / "cx.toml"
        before = config.read_text()
        config.write_text(before.replace("version = 1", "version = 2"))
        self.cmd(*run, status=1)
        config.write_text(before)
        self.assertIn("x = 48", self.cmd(*run).stdout)
        self.assertIn("x = 16", self.cmd("dev", "watch", "--session", "new", "--once").stdout)
        self.cmd("dev", "watch", "--session", "../escape", "--once", status=1)

    def test_24_ci_evidence(self):
        self.aurora()
        flags = ["ci", "--workspace", "--offline", "--allow-tools", "--sandbox"]
        first = self.arena / "first"
        self.cmd(*flags, "--out", first, status=1)
        self.assertFalse(first.exists())
        self.cmd("lock", "--dev", "--workspace", "--offline")
        record = self.data(*flags, "--artifacts", "--out", first)
        self.assertEqual(record["status"], 0)
        self.assertEqual(len(record["tests"]), 7)
        self.assertTrue((first / "artifacts").is_dir())
        self.assertNotIn("aurora::", json.dumps(record))
        for file, digest in json.loads((first / "files.json").read_text()).items():
            self.assertEqual(hashlib.sha256((first / file).read_bytes()).hexdigest(), digest)
        self.cmd(*flags, "--out", first, status=1)
        nxt = self.arena / "repeat"
        self.cmd(*flags, "--out", nxt, "--since", first)
        self.assertEqual(json.loads((nxt / "comparison.json").read_text()), {})
        self.assertFalse((nxt / "artifacts").exists())
        source = self.cwd / "apps/viewer/src/main.cpp"
        source.write_text(source.read_text() + "\n#error private_input_DO_NOT_EXPORT\n")
        bad = self.arena / "failed"
        result = self.data(*flags, "--out", bad, "--since", first, status=1)
        self.assertNotEqual(result["stages"]["check"], 0)
        details = (bad / "details.json").read_text()
        self.assertNotIn("private_input_DO_NOT_EXPORT", details)
        self.assertTrue(json.loads(details)["diagnostics"])
        self.cmd(*flags, "--out", self.arena / "last", "--since", bad, status=1)

    def test_25_tuning_requires_review_and_evidence(self):
        shutil.copytree(
            SOURCE / "examples/dispatch",
            self.cwd,
            dirs_exist_ok=True,
            ignore=shutil.ignore_patterns(".cx", "cx.lock", "cx.dispatch.lock"),
        )
        config = self.cwd / "cx.toml"
        original = config.read_text()
        config.write_text(original.replace('["scalar", "unrolled"]', '["scalar", "unrolled", "invalid"]'))
        command = ["tune", "sum", "--repeat", "3", "--warmup", "1", "--sandbox"]
        result = self.data(*command)["cases"]["dispatch/sum"]
        self.assertTrue(result["eligible"])
        self.assertFalse((self.cwd / "cx.dispatch.lock").exists())
        for bucket in result["buckets"].values():
            self.assertIn(bucket["choice"], ["scalar", "unrolled"])
            self.assertEqual(bucket["results"]["invalid"]["status"], "excluded")
            self.assertEqual(bucket["results"]["scalar"]["samples"], 3)
        self.cmd("evidence", "tune", "sum", "--approve", "0" * 64, status=1)
        self.cmd("evidence", "tune", "sum", "--approve", result["digest"])
        self.assertEqual(
            self.data("evidence", "tune", "sum", "--show")["cases"]["dispatch/sum"]["buckets"], result["buckets"]
        )
        self.assertIn("8355840", self.cmd("run", "--release", "--", "large").stdout)
        self.assertIn("scalar 32640", self.cmd("run", "--", "small").stdout)
        self.cmd("run", "--release", "--", "unknown", status=None)
        config.write_text(original.replace("32_640", "16"))
        self.assertIn("stale", self.cmd("build", "--release", status=1).stderr)
        self.cmd("evidence", "tune", "sum", "--approve", result["digest"], status=1)
        failure = self.data(*command, status=1)["cases"]["dispatch/sum"]
        self.assertFalse(failure["eligible"])
        self.assertIsNone(failure["buckets"]["small"]["choice"])
        self.cmd("evidence", "tune", "sum", "--approve", failure["digest"], status=1)

    def test_26_layout_and_resolution(self):
        self.cmd("init", "resolution")
        source = self.save(
            "src/main.cpp",
            """struct Header { unsigned char kind; unsigned size; };
constexpr int magic=42;
[[nodiscard]] int pick(long n){return n;}
template<class T> requires(sizeof(T)>2) int id(T x){return x;}
int main(){return pick(0)+id(magic);}
""",
        )
        self.data("inspect", "ast", "--save", "v1")
        call = self.data("inspect", "query", "overloads", "pick")[0]
        self.assertEqual(call["argumentConversions"][0]["casts"], ["IntegralCast"])
        self.assertFalse(call["candidateSetComplete"])
        self.assertEqual(self.data("inspect", "query", "callers", "pick")[0]["qualified"], "main")
        self.assertEqual(len(self.data("inspect", "query", "callees", "main")), 2)
        self.assertEqual(self.data("inspect", "query", "layout", "Header")[0]["layout"]["fields"][1]["offsetBits"], 32)
        self.assertEqual(self.data("inspect", "query", "constants", "magic")[0]["constant"], "42")
        self.assertIn("nodiscard", self.data("inspect", "query", "annotations", "pick")[0]["attributes"])
        self.assertTrue(self.data("inspect", "query", "constraints", "id"))
        source.write_text(
            source.read_text()
            .replace("unsigned size", "unsigned long size")
            .replace("int main()", "int pick(int n){return n;}\nint main()")
        )
        changes = self.data("inspect", "diff", "--semantic", "--since", "v1")
        call = next(row for row in changes if row["kind"] == "calls" and row["anchor"][2] == "pick(0)")
        self.assertEqual(call["after"][0]["conversions"][0]["casts"], [])
        self.assertTrue(any(row["anchor"][1] == "Header" for row in changes))
        self.assertEqual(len(self.data("inspect", "query", "overloads", "pick")[0]["indexedDeclarations"]), 2)

    def test_27_documentation_release_gate(self):
        self.cmd("init", "--lib", "widgets")
        source = self.save(
            "src/lib.cppm",
            """export module pkg_widgets;
export struct Header { unsigned char r; unsigned count; };
export int answer(){return 42;}
""",
        )
        output = self.arena / "first api"
        record = self.data("doc", "--save", "initial", "--out", output)
        package = self.data("pkg", "pack", "--api-since", "initial", "--dry-run")
        self.assertEqual(package["apiComparison"]["candidate"], record["surfaceSha256"])
        source.write_text(source.read_text() + "export int answer(int n){return n;}\n")
        changed = self.data("doc", "--since", "initial", "--deny-breaking")["comparison"]
        self.assertTrue(changed["review"])
        self.assertFalse(changed["breaking"])
        source.write_text(source.read_text().replace("unsigned count", "unsigned long count"))
        bad = self.data("doc", "--since", output / "api.json", "--deny-breaking", status=1)
        self.assertGreater(bad["comparison"]["breaking"], 0)
        self.cmd("pkg", "pack", "--api-since", "initial", "--dry-run", status=1)
        damaged = dict(record, surfaceSha256="0" * 64)
        self.save("bad.json", json.dumps(damaged))
        self.cmd("doc", "--since", "bad.json", status=1)

    def test_28_workspace_exclude(self):
        self.save(
            "cx.toml", '[workspace]\ndefault="app"\nexclude=["samples"]\n[workspace.members]\napp="app"\n'
        )
        self.save("app/cx.toml", '[package]\nname="app"\n')
        self.save("samples/a/cx.toml", '[package]\nname="independent"\n')
        self.save("other/cx.toml", '[package]\nname="other"\n')
        doc = json.loads(self.cmd("project", "config", cwd=self.cwd / "samples/a").stdout)
        self.assertEqual(doc["name"], "independent")
        self.cmd("project", "config", cwd=self.cwd / "other", status=1)
        self.save(
            "cx.toml", '[workspace]\ndefault="app"\nexclude=["app"]\n[workspace.members]\napp="app"\n'
        )
        self.cmd("project", "config", status=1)

    def test_29_calendar_and_link_inputs(self):
        self.save("cx.toml", '[package]\nname="dates"\n[native]\nkind="app"\nsources=["main.cpp"]\n')
        source = self.save("main.cpp", "#include <cstdio>\nint main() {puts(__DATE__);}\n")
        for compiler in ("clang", "gcc"):
            flags = ["build", "--compiler", compiler]
            epoch = {"SOURCE_DATE_EPOCH": "86400"}
            first = self.data(*flags, env=epoch)
            second = self.data(*flags, env=epoch)
            self.assertTrue(second["timings"]["projectTreeHit"])
            self.assertEqual(second["cached"], 1)
            self.assertEqual(second["linkStatus"]["dates"], "cached")
            out = Path(first["outputs"]["dates"])
            first_hash = hashlib.sha256(out.read_bytes()).hexdigest()
            changed = self.data(*flags, env={"SOURCE_DATE_EPOCH": "172800"})
            self.assertEqual(changed["compiled"], 1)
            self.assertNotEqual(first_hash, hashlib.sha256(out.read_bytes()).hexdigest())
        source.write_text("#include <cstdio>\nint main(){puts(__TIME__);}\n")
        self.data("build")
        self.assertEqual(self.data("build")["compiled"], 1)
        source.write_text("#include <cstdio>\nint main(){puts(__TIMESTAMP__);}\n")
        self.data("build")
        self.assertEqual(self.data("build")["compiled"], 1)
        source.write_text("int main(){return 0;}\n")
        self.data("build")
        source.write_text(source.read_text() + "// changed prose\n")
        same = self.data("build")
        self.assertEqual(same["compiled"], 1)
        self.assertEqual(same["linkStatus"]["dates"], "cached")
        self.save("extra.h", "// header appears\n")
        self.assertFalse(self.data("build")["timings"]["projectTreeHit"])
        self.assertTrue(self.data("build")["timings"]["projectTreeHit"])

    def test_30_boundary_contracts(self):
        import struct

        shutil.copytree(
            SOURCE / "examples/codec",
            self.cwd,
            dirs_exist_ok=True,
            ignore=shutil.ignore_patterns(".cx", "cx.lock"),
        )
        config = self.cwd / "cx.toml"
        source = self.cwd / "src/lib.cppm"
        source.write_text(
            source.read_text().replace(
                "    if (input.size() %", "    if (input.size() == 1) throw 7;\n    if (input.size() %"
            )
        )
        config.write_text(
            config.read_text()
            + '\n[boundary.decode.cases.throw]\ninput=[17]\nexpected=[]\nstatus="exception"\n'
        )
        output = self.arena / "validated"
        report = self.data("evidence", "boundary", "decode", "--out", output, "--sandbox")
        self.assertTrue(report["passed"])
        for mode, rows in report["cases"].items():
            self.assertEqual(rows["red/cancel"]["status"], "cancelled")
            self.assertEqual(rows["red/capacity"]["status"], "invalid")
            self.assertEqual(rows["throw"]["status"], "exception")
            self.assertEqual(rows["red"]["transferBytes"], 36 if mode == "process" else 0)
            self.assertEqual(
                rows["red"]["outputSha256"], hashlib.sha256(bytes([255, 0, 0, 128])).hexdigest()
            )
        worker = output / "bin/cx_decode-worker"
        raw = b"CXB1" + struct.pack("<III", 0, 4, 4) + bytes([0, 0, 255, 128])
        reply = subprocess.run([worker], input=raw, capture_output=True, timeout=10, check=True)
        self.assertEqual(reply.stdout, b"CXR1" + struct.pack("<II", 0, 4) + bytes([255, 0, 0, 128]))
        for packet in (b"", raw + b"A", raw[:14], b"CXB1" + struct.pack("<III", 0, 2**30, 4)):
            self.assertNotEqual(
                subprocess.run([worker], input=packet, capture_output=True, timeout=10).returncode, 0
            )
        consumer = self.save(
            "consumer.c",
            """#include "cx_decode.h"
int main(void) {
    uint8_t in[4]={0,0,255,128}, out[4];
    uint32_t n;
    if (cx_decode_v1(in,4,out,4,&n,0) || n!=4 || out[0]!=255 || out[3]!=128) return 1;
    if (cx_decode_v1(in,4,out,4,&n,1)!=1 || n) return 2;
    if (cx_decode_v1(0,4,out,4,&n,0)!=2 || n) return 3;
    return 0;
}
""",
        )
        client = self.arena / "native"
        self.cmd(
            "-std=c17",
            "-I",
            output / "include",
            consumer,
            "-L",
            output / "lib",
            "-lcx_decode",
            "-Wl,-rpath," + str(output / "lib"),
            "-o",
            client,
            tool="cc",
        )
        self.cmd(tool=client.with_suffix(".exe") if WINDOWS else client,
                 env={"PATH":str(output / "lib") + os.pathsep + self.env["PATH"]})
        self.cmd("evidence", "boundary", "decode", "--mode", "builtin", "--since", output)
        source.write_text(source.read_text().replace("output[i] = input[i + 2]", "output[i] = input[i]"))
        invalid = self.arena / "bad candidate"
        broken = self.data("evidence", "boundary", "decode", "--out", invalid, "--since", output, status=1)
        self.assertFalse(broken["cases"]["process"]["red"]["passed"])
        self.assertFalse(invalid.exists())
        config.write_text(config.read_text().replace('output-format = "rgba8"', 'output-format = "bgra8"'))
        self.assertIn(
            "contract differs", self.cmd("evidence", "boundary", "decode", "--since", output, status=1).stderr
        )
        config.write_text(config.read_text().replace('ownership = "caller"', ""))
        self.cmd("project", "config", status=1)

    def test_31_frozen_ci(self):
        self.cmd("init", "--lib", "foo")
        self.cmd("lock", "--dev")
        base = self.data("evidence", "change", "save", "basis", "--sandbox", "--locked", "--offline")
        flags = ["ci", "--offline", "--sandbox", "--frozen", "basis", "--frozen-id"]
        wrong = self.data(*flags, "0" * 64, "--out", self.arena / "tampered", status=1)
        self.assertNotIn("test", wrong["stages"])
        flags.append(base["id"])
        first = self.arena / "original"
        proof = self.data(*flags, "--out", first)
        self.assertEqual(proof["frozen"]["cases"], 1)
        self.assertEqual(len(proof["tests"]), 1)
        flags += ["--since", first, "--report-sha256"]
        self.cmd(*flags, "f" * 64, "--out", self.arena / "invalid", status=1)
        self.assertFalse((self.arena / "invalid").exists())
        flags.append(hashlib.sha256((first / "report.json").read_bytes()).hexdigest())
        source = self.cwd / "src/lib.cppm"
        source.write_text(source.read_text() + "// harmless change\n")
        second = self.data(*flags, "--out", self.arena / "candidate")
        self.assertEqual(second["frozen"]["edits"], 1)
        self.assertEqual(second["status"], 0)
        test = self.cwd / "tests/answer.cpp"
        test.write_text(test.read_text() + "// attempted change to a frozen test\n")
        third = self.data(*flags, "--out", self.arena / "untrusted", status=1)
        self.assertEqual(third["frozen"]["excludedEdits"], 1)
        self.assertNotIn("check", third["stages"])

    def test_32_scenario_and_locked_defaults(self):
        self.aurora()
        expr = "aurora::shrink2({255,0,0,255},{0,0,255,0})"
        self.cmd(
            "evidence", "scenario",
            "pin",
            "red",
            expr,
            "-p",
            "image",
            "--evaluation",
            "both",
            "--expect",
            "[255,0,0,128]",
            "--sandbox",
        )
        self.cmd("lock", "--dev", "--workspace", "--offline")
        locked = (self.cwd / "cx.lock").read_bytes()
        result = self.data(
            "ci",
            "--offline",
            "--workspace",
            "--sandbox",
            "--allow-tools",
            "--scenario",
            "red",
            "--out",
            self.arena / "first",
        )
        self.assertEqual(result["scenarios"]["red"]["status"], "passed")
        self.assertTrue(result["scenarios"]["red"]["constantMatchesRuntime"])
        self.assertEqual((self.cwd / "cx.lock").read_bytes(), locked)
        self.cmd("evidence", "scenario", "replay", "red", "--cpp", "26", status=1)
        self.assertEqual((self.cwd / "cx.lock").read_bytes(), locked)

    def test_33_relative_memory(self):
        self.aurora()
        image = self.cwd / "packages/image"
        cfg = image / "cx.toml"
        cfg.write_text(
            cfg.read_text().replace(
                "peak-extra-bytes = 16_777_216", "peak-extra-bytes = 16_777_216\npeak-increase-bytes = 0"
            )
        )
        flags = ["test", "-p", "image", "--filter", "thumbnail", "--sandbox"]
        key = "image/thumbnail/sample"
        row = lambda r: r["cases"][key]
        self.assertEqual(row(self.data(*flags, status=1))["peakComparison"], "missing-baseline")
        self.assertEqual(row(self.data(*flags, "--save", "ref"))["peakComparison"], "recorded")
        self.assertEqual(row(self.data(*flags, "--since", "ref"))["peakComparison"], "passed")
        self.cmd(*flags, "--since", "ref", "--release", status=1)
        self.cmd(*flags, "--since", "ref", "--save", "ref", status=1)
        self.cmd("lock", "--dev", "-p", "image", "--offline")
        ci = ["ci", "-p", "image", "--sandbox", "--offline"]
        out = self.arena / "first"
        self.assertEqual(self.data(*ci, "--record-baseline", "--out", out)["mode"], "record-baseline")
        self.assertEqual(
            self.data(*ci, "--out", self.arena / "second", "--since", out)["tests"][key]["peakComparison"],
            "passed",
        )
        source = image / "tests/thumbnail.cpp"
        source.write_text(
            source.read_text().replace("row(memory);", "row(memory);\n            row.reserve(4096);")
        )
        data = self.data(*flags, "--affected", "--since", "ref", status=1)
        self.assertEqual(row(data)["peakComparison"], "exceeded")
        self.assertGreater(row(data)["peakIncreaseBytes"], 0)
        self.assertEqual(
            row(self.data("evidence", "compare", "ref", "-p", "image", "--filter", "thumbnail", "--sandbox", status=1))[
                "peakComparison"
            ],
            "exceeded",
        )
        actual = self.data(*ci, "--out", self.arena / "third", "--since", out, status=1)
        self.assertEqual(actual["tests"][key]["peakComparison"], "exceeded")

    def test_34_publish_immutable_sources(self):
        registry = self.arena / "registry"
        args = [
            "publish",
            "--index-dir",
            registry,
            "--owner",
            "demo",
            "--project",
            "shapes",
            "--require-license",
        ]
        cfg = self.save(
            "cx.toml", '[package]\nname = "shapes"\nversion = "1.0.0"\nexports = ["geometry"]\n'
        )
        source = self.save("src/lib.cppm", "export module geometry;\nexport int sides(){return 4;}\n")
        self.cmd(*args, "--dry-run", status=1)
        self.assertFalse(registry.exists())
        cfg.write_text(cfg.read_text() + 'license = "MIT"\n')
        before = self.data("doc", "--save", "v1", "--out", self.arena / "doc")
        lock = (self.cwd / "cx.lock").read_bytes()
        downstream = self.save("examples/consumer.cpp", "int main(){return sides()!=4;}\n")
        checks = ["--api-since", "v1", "--consumer", downstream, "--run-consumer"]
        preview = self.data(*args, *checks, "--dry-run")
        self.assertEqual(preview["packages"]["shapes"]["api"]["candidate"], before["surfaceSha256"])
        self.assertEqual(preview["packages"]["shapes"]["behavior"], "passed")
        self.assertFalse(registry.exists())
        self.assertEqual((self.cwd / "cx.lock").read_bytes(), lock)
        downstream.write_text("int main(){return 3;}\n")
        self.cmd(*args, *checks, status=1)
        self.assertFalse(registry.exists())
        downstream.write_text("int main(){return sides()!=4;}\n")
        actual = self.data(*args, *checks)
        self.assertEqual(actual["added"], ["shapes@1.0.0"])
        self.assertEqual(actual["indexSha256"], preview["indexSha256"])
        index = registry / "index.json"
        self.assertEqual(hashlib.sha256(index.read_bytes()).hexdigest(), actual["indexSha256"])
        self.assertEqual(self.data(*args)["added"], [])
        old = index.read_bytes()
        source.write_text(source.read_text().replace("return 4", "return 5"))
        self.cmd(*args, status=1)
        self.assertEqual(index.read_bytes(), old)
        cfg.write_text(cfg.read_text().replace("1.0.0", "1.1.0"))
        self.assertEqual(self.data(*args)["added"], ["shapes@1.1.0"])
        source.unlink()
        self.env["CX_INDEX"] = str(registry)
        for version, sides in [("1.0.0", 4), ("1.1.0", 5)]:
            self.cwd = self.arena / ("independent " + version)
            self.save("cx.toml", f'[package]\nname = "reader"\n[dependencies]\nshapes = "{version}"\n')
            self.save("src/main.cpp", f"import geometry;\nint main(){{return sides()!={sides};}}\n")
            self.cmd("lock", "--offline")
            self.cmd("run", "--locked", "--offline", "--sandbox")

    def test_35_scoped_pins(self):
        import tomllib

        self.aurora()
        self.cmd("toolchain", "pin", "clang")
        fragment = self.cwd / "cx.toolchain.toml"
        saved = fragment.read_text()
        values = tomllib.loads(saved)["policy"]["target"][HOST]["toolchain"]
        self.assertEqual(values["compiler"], "clang")
        self.assertNotIn("[policy.target]\n", saved)
        self.assertNotIn("[policy]\n", saved)
        self.cmd("lock", "--workspace", "--dev")
        self.cmd("build", "-p", "image", "--locked", "--offline")
        self.cmd("build", "-p", "image", "--compiler", "gcc", status=1)
        self.cmd("toolchain", "pin", "clang", "--target", HOST)
        self.assertEqual(fragment.read_text(), saved)
        fragment.write_text(saved + "# a human edit\n")
        self.cmd("toolchain", "pin", "gcc", status=1)
        self.assertEqual(fragment.read_text(), saved + "# a human edit\n")
        fragment.write_text(saved)
        self.cmd("toolchain", "pin", "gcc")
        self.assertEqual(
            tomllib.loads(fragment.read_text())["policy"]["target"][HOST]["toolchain"]["compiler"],
            "gcc",
        )
        self.cmd("fmt", "--check", "--workspace")
        self.save("cx.fake.toml", '[policy.target.invalid.toolchain]\ncompiler = "gcc"\n')
        self.cmd("project", "plan", status=1)

    def test_36_manifest_explanations(self):
        import tomllib

        self.aurora()
        config = self.data("project", "config", "--check", "--workspace")
        self.assertEqual(config["status"], "valid")
        self.assertEqual(len(config["packages"]), 5)
        merged = self.cmd("project", "config", "--workspace", "--toml").stdout
        self.assertEqual(tomllib.loads(merged), tomllib.loads((self.cwd / "cx.toml").read_text()))
        self.assertEqual(len(self.data("project", "config", "--workspace")), 5)
        field = self.data(
            "project", "config", "-p", "image", "--explain", "scenarios.thumbnail.budget.peak-extra-bytes"
        )
        self.assertEqual(field["value"], 16777216)
        source = field["definitions"][0]
        self.assertEqual(source["file"], "packages/image/cx.toml")
        line = (self.cwd / source["file"]).read_text().splitlines()[source["line"] - 1]
        self.assertTrue(line[source["column"] - 1 :].startswith("16_777_216"))
        rhs = self.data(
            "project", "config", "-p", "image", "--experiment", "reflect", "--explain", "requires.reflection"
        )
        self.assertTrue(rhs["value"])
        self.assertEqual(rhs["definitions"][0]["kind"], "experiment")
        self.assertFalse((self.cwd / "cx.lock").exists())
        self.assertFalse((self.cwd / ".cx").exists())
        self.cmd("project", "config", "--check", "--workspace", "-p", "image", status=1)
        self.cmd("project", "config", "-p", "image", "--explain", "requires.unknown", status=1)
        self.cmd("project", "config", "--toml", "--target", "linux-x64", status=1)
        self.cmd("toolchain", "pin", "gcc")
        pinned = self.data("project", "config", "-p", "image", "--explain", "toolchain.compiler")
        self.assertEqual(pinned["definitions"][0]["file"], "cx.toolchain.toml")
        self.assertEqual(pinned["value"], "gcc")
        self.save("packages/image/cx.bad.toml", "[unknown]\nflag = 1\n")
        self.cmd("project", "config", "--workspace", "--check", status=1)

    def test_37_linker_receipts(self):
        import stat

        self.save("cx.toml", '[package]\nname = "linking"\n')
        self.save("src/lib.cppm", "export module library;\nexport int id(){return 7;}\n")
        main = self.save("src/main.cpp", "import library;\nint main(){return id()!=7;}\n")
        for compiler in ("gcc", "clang"):
            flags = ["build", "--compiler", compiler]
            original = self.data(*flags)
            record = original["linkDetails"]["linking"]
            self.assertTrue(record["cacheable"])
            self.assertGreater(record["externalInputs"], 1)
            output = Path(original["outputs"]["linking"])
            image = output.read_bytes()
            self.assertEqual(hashlib.sha256(image).hexdigest(), record["outputSha256"])
            self.assertEqual(self.data(*flags)["linkDetails"]["linking"]["status"], "cached")
            main.write_text(main.read_text().replace("!=7", "!=8"))
            self.assertEqual(self.data(*flags)["linkDetails"]["linking"]["status"], "linked")
            self.assertNotEqual(output.read_bytes(), image)
            main.write_text(main.read_text().replace("!=8", "!=7"))
            self.assertEqual(self.data(*flags)["linkDetails"]["linking"]["status"], "restored")
            self.assertEqual(image, output.read_bytes())
            self.assertTrue(output.stat().st_mode & stat.S_IXUSR)
            output.write_bytes(b"damaged")
            self.assertEqual(self.data(*flags)["linkDetails"]["linking"]["status"], "restored")
            self.cmd("run", "--compiler", compiler, "--sandbox")
            self.assertEqual(self.data(*flags, "--rebuild")["linkDetails"]["linking"]["status"], "linked")

    def test_38_library_search_and_mutations(self):
        libdir = self.arena / "external libs"
        high = self.arena / "higher precedence"
        for d in (libdir, high):
            d.mkdir()
        self.env["LIBRARY_PATH"] = os.pathsep.join(map(str, [high, libdir]))
        self.save(
            "cx.toml",
            '[package]\nname = "live"\n[native]\nkind = "app"\nsources = ["main.cpp"]\nlink = ["-lcx_probe"]\n',
        )
        self.save(
            "main.cpp",
            '#include <cstdio>\nextern "C" int number();\nint main(){std::printf("%d",number());}\n',
        )

        def archive(n):
            obj, lib = self.arena / "probe.o", self.arena / "staged.a"
            self.cmd(
                "-x", "c", "-c", "-", "-o", obj, stdin=f"int number(void){{return {n};}}\n", tool="gcc"
            )
            self.cmd("rcsD", lib, obj, tool="ar")
            return lib.read_bytes()

        library = libdir / "libcx_probe.a"
        library.write_bytes(archive(7))
        self.assertEqual(self.cmd("run").stdout.strip(), "7")
        first = self.data("build")
        self.assertEqual(first["linkStatus"]["live"], "cached")
        self.assertGreater(first["linkDetails"]["live"]["externalInputs"], 1)
        stamp = library.stat()
        library.write_bytes(archive(8))
        os.utime(library, ns=(stamp.st_atime_ns, stamp.st_mtime_ns))
        second = self.data("build")
        self.assertEqual(second["compiled"], 0)
        self.assertEqual(second["linkStatus"]["live"], "linked")
        self.assertEqual(self.cmd("run").stdout.strip(), "8")
        (high / "libcx_probe.a").write_bytes(archive(9))
        self.assertEqual(self.cmd("run").stdout.strip(), "9")
        safe = Path(second["outputs"]["live"])
        prior = safe.read_bytes()
        (high / "libcx_probe.a").write_bytes(b"not an archive")
        self.cmd("build", status=1)
        self.assertEqual(safe.read_bytes(), prior)

    def test_39_prune_by_budget(self):
        self.cmd("init", "--lib", "shrink")
        self.cmd("test", "--save", "proof")
        lock = (self.cwd / "cx.lock").read_bytes()
        before = self.data("cache", "verify")
        self.assertGreater(before["actions"], 1)
        self.cmd("cache", "stats", "--max-bytes", "1", status=1)
        self.cmd("cache", "prune", "--max-bytes", "32MB", status=1)
        self.cmd("cache", "prune", "--max-bytes", "9999999999999999TiB", status=1)
        limit = str(before["bytes"] // 2)
        args = ["cache", "prune", "--max-bytes", limit]
        trial = self.data(*args, "--dry-run")
        self.assertGreater(trial["detachedBytes"], 0)
        self.assertEqual(self.data("cache", "stats")["bytes"], before["bytes"])
        actual = self.data(*args)
        self.assertEqual(trial["remainingBytes"], actual["remainingBytes"])
        self.assertLessEqual(actual["remainingBytes"], int(limit))
        self.assertEqual(self.data("cache", "verify")["bytes"], actual["remainingBytes"])
        self.assertFalse(self.data("cache", "verify")["staleMaps"])
        self.assertEqual(self.data("cache", "prune", "--max-bytes", "0KiB")["remainingBytes"], 0)
        self.cmd("clean")
        self.cmd("evidence", "compare", "proof", "--offline", "--locked")
        self.assertEqual(lock, (self.cwd / "cx.lock").read_bytes())

    def test_40_format_native_workspace(self):
        self.save(
            "cx.toml",
            '[workspace]\ndefault = "program"\n[workspace.members]\nprogram = "members/program"\n',
        )
        cfg = self.save(
            "members/program/cx.toml",
            '[package]\nname="program"\n[native]\nkind="app"\nsources=["code/main.cpp"]\n',
        )
        source = self.save("code/main.cpp", "int main( ){return 0;}\n")
        other = self.save("code/not-selected.cpp", "int untouched( ){return 0;}\n")
        before = [p.read_bytes() for p in (cfg, source, other)]
        output = self.cmd("fmt", "--check", "--workspace", "-j", "3", status=1).stdout
        self.assertIn("code/main.cpp", output)
        self.assertNotIn("not-selected", output)
        self.assertEqual(before, [p.read_bytes() for p in (cfg, source, other)])
        self.cmd("fmt", "--workspace", "-j", "2")
        self.assertEqual(source.read_text(), "int main() { return 0; }\n")
        self.assertEqual(cfg.read_text().splitlines()[1], 'name = "program"')
        self.assertEqual(other.read_bytes(), before[2])
        self.cmd("fmt", "--workspace", "--check")
        source.unlink()
        source.symlink_to(other)
        self.cmd("fmt", "--workspace", status=1)
        self.assertEqual(other.read_bytes(), before[2])

    def test_41_doc_json_and_failure(self):
        self.cmd("init", "--lib", "math")
        self.cmd("test", "--save", "v1")
        source = self.save("examples/demo.cpp", "int main(){return 0;}\n")
        good = self.data("doc", "--test", "--save", "v1", "--out", self.arena / "good")
        self.assertEqual(good["passed"], 1)
        self.assertEqual(good["failed"], 0)
        self.assertEqual(good["notRun"], 0)
        self.assertFalse(self.data("evidence", "compare", "v1")["changes"])
        source.write_text("int main(){return 3;}\n")
        directory = self.arena / "failed"
        bad = self.data("doc", "--test", "--save", "bad", "--out", directory, status=1)
        self.assertEqual(bad["failed"], 1)
        self.assertEqual(bad["examples"][0]["status"], "failed")
        self.assertEqual(json.loads((directory / "api.json").read_text()), bad)
        self.cmd("doc", "--since", "bad", status=1)

    def test_42_toml_diagnostic_locations(self):
        self.save("cx.toml", "[package]\nname = 'rocket'\n")
        frag = self.cwd / "cx.custom.toml"

        def rejected(text):
            frag.write_text(text)
            info = self.data("project", "config", "--check", status=1)
            self.assertEqual(info["format"], "cx-config-check/1")
            self.assertEqual(info["status"], "invalid")
            (item,) = info["diagnostics"]
            self.assertEqual(item["code"], "toml")
            self.assertEqual(Path(item["file"]), frag)
            self.assertIn(f"{frag.as_posix()}:{item['line']}:{item['column']}", self.cmd("project", "config", status=1).stderr)
            return item

        item = rejected("# 主项目\n[package]\ncpp = '23'\n")
        self.assertEqual((item["field"], item["line"], item["column"]), ("package.cpp", 3, 7))
        item = rejected("[package]\n  'miss.pelled' = true\n")
        self.assertEqual((item["field"], item["line"], item["column"]), ('package."miss.pelled"', 2, 3))
        item = rejected('[package]\nauthors = [\n    "Ada",\n    7,\n]\n')
        self.assertEqual((item["field"], item["line"], item["column"]), ("package.authors[1]", 4, 5))
        item = rejected('[package]\n    name = "conflict"\n')
        self.assertEqual((item["field"], item["line"], item["column"]), ("package.name", 2, 5))
        (first,) = item["related"]
        self.assertEqual(
            (Path(first["file"]), first["line"], first["column"]), (self.cwd / "cx.toml", 2, 1)
        )
        self.assertEqual(rejected("[package]\ncpp =\n")["line"], 2)
        self.assertEqual(rejected("[package]\ncpp = nan\n")["line"], 2)
        self.assertEqual(rejected("[package]\ncpp = 2026-12-20\n")["line"], 2)
        frag.write_text("[package]\ncpp = 23\n")
        self.assertEqual(self.data("project", "config", "--check")["status"], "valid")
        self.assertFalse((self.cwd / "cx.lock").exists())
        self.assertFalse((self.cwd / ".cx").exists())

    def test_43_toml_fragment_edits(self):
        import tomllib

        self.cmd("init", "multifile")
        main = self.cwd / "cx.toml"
        original = main.read_bytes()
        deps = self.save("cx.deps.toml", "# 依赖\n[dependencies] # 保留\n")
        source = self.save("cx.registry.toml", "# 目录\n[origins]\n")
        lock = self.cwd / "cx.lock"
        initial = [p.read_bytes() for p in (main, deps, source)]
        preview = self.cmd("add", "bcr:fmt", "--dry-run").stdout
        self.assertIn("cx.deps.toml", preview)
        self.assertIn("cx.registry.toml", preview)
        self.assertEqual(initial, [p.read_bytes() for p in (main, deps, source)])
        self.assertFalse(lock.exists())
        self.cmd("add", "bcr:fmt")
        self.assertEqual(tomllib.loads(deps.read_text())["dependencies"]["fmt"], "12.2.1")
        self.assertIn("fmt", tomllib.loads(source.read_text())["origins"])
        self.assertEqual(main.read_bytes(), original)
        self.assertIn("# 保留", deps.read_text())
        self.cmd("build", "--locked", "--offline")
        locked = lock.read_bytes()
        installed = [p.read_bytes() for p in (main, deps, source)]
        self.cmd("remove", "fmt", "--dry-run")
        self.assertEqual(installed, [p.read_bytes() for p in (main, deps, source)])
        self.assertEqual(locked, lock.read_bytes())
        lock.write_text("broken")
        self.cmd("remove", "fmt", status=1)
        self.assertEqual(installed, [p.read_bytes() for p in (main, deps, source)])
        self.assertEqual(lock.read_text(), "broken")
        lock.write_bytes(locked)
        self.cmd("remove", "fmt")
        self.assertEqual(initial, [p.read_bytes() for p in (main, deps, source)])
        self.cmd("build", "--locked", "--offline")
        deps.write_bytes(b"\xef\xbb\xbf[dev-dependencies]\r\n# test only\r\n")
        before = deps.read_bytes()
        self.cmd("add", "aurora-image", "--dev")
        self.assertIn(b"aurora-image", deps.read_bytes())
        self.assertEqual(main.read_bytes(), original)
        self.cmd("remove", "aurora-image")
        self.assertEqual(deps.read_bytes(), before)
        deps.write_text("private-dependencies = {} # local\n")
        self.cmd("add", "aurora-image", "--private")
        self.assertIn("# local", deps.read_text())
        self.assertEqual(main.read_bytes(), original)
        self.cmd("remove", "aurora-image")
        self.assertEqual(deps.read_text(), "private-dependencies = {} # local\n")

    def test_44_dotted_toml_edits(self):
        import tomllib

        self.cmd("init", "dotted")
        deps = self.cwd / "cx.dependencies.toml"
        beginning = b"\xef\xbb\xbf"
        authored = beginning + b'"dependencies"."aurora-image" = "^0.1.0"  # [dependencies]\r\n'
        deps.write_bytes(authored)
        self.cmd("add", "fmt")
        self.assertTrue(deps.read_bytes().startswith(beginning + b"dependencies.fmt"))
        self.assertEqual(
            tomllib.loads(deps.read_text(encoding="utf-8-sig"))["dependencies"]["fmt"], "^12.2.1"
        )
        self.cmd("remove", "fmt")
        self.assertEqual(deps.read_bytes(), authored)
        self.cmd("remove", "aurora-image")
        self.assertEqual(deps.read_bytes(), beginning + b"# [dependencies]\r\n")
        self.assertEqual(self.data("project", "config", "--check")["status"], "valid")

    def test_45_independent_header_groups(self):
        project = self.save(
            "cx.toml",
            """[package]
name = "pipelined"
[native]
kind = "app"
sources = ["slow.cpp", "quick.cpp", "main.cpp"]

[[native.precompile]]
headers = ["slow.hpp"]
sources = ["slow.cpp"]

[[native.precompile]]
headers = ["quick.hpp"]
sources = ["quick.cpp"]
""",
        )
        self.save("slow.hpp", "#define SLOW 1\n")
        self.save("quick.hpp", "#define QUICK 2\n")
        self.save("slow.cpp", "int slow(){return SLOW;}\n")
        self.save("quick.cpp", "int quick(){return QUICK;}\n")
        self.save("main.cpp", "int slow(); int quick(); int main(){return slow()+quick()!=3;}\n")
        # A handshake, not a wall-clock speed test. The slower PCH refuses to
        # finish before both the independent source and a consumer of the
        # other header have entered the compiler.
        wrapper = self.arena / "observe-gcc"
        wrapper.write_text(
            """#!/usr/bin/env python3
from pathlib import Path
import os,sys,time
root = Path(__file__).parent
args=sys.argv[1:]
if 'c++-header' in args and any(
    'slow.hpp' in Path(s).read_text() for s in args if s.endswith('.hpp') and Path(s).is_file()
):
    deadline = time.monotonic()+15
    while not all((root/file).exists() for file in ('quick.cpp','main.cpp')):
        if time.monotonic()>deadline:
            raise RuntimeError('unrelated work waited for the slow header')
        time.sleep(0.01)
if '-c' in args:
    for s in args:
        if Path(s).name in ('main.cpp','quick.cpp'):
            (root/Path(s).name).touch()
os.execvp('g++',['g++',*args])
"""
        )
        wrapper=self.helper(wrapper)
        self.env["CX_CXX"] = str(wrapper)
        cold = self.data("build", "-j", "3", "--compiler", "gcc")
        self.assertEqual((cold["compiled"], len(cold["precompiledHeaders"])), (3, 2))
        self.assertTrue(cold["timings"]["pchWithinPipeline"])
        self.assertGreaterEqual(cold["timings"]["unitsReleasedBeforeAllPch"], 2)
        self.assertGreaterEqual(cold["timings"]["pipelineMs"], cold["timings"]["pchMs"])
        self.cmd("run", "-j", "1")
        self.assertEqual(self.data("build", "-j", "3")["compiled"], 0)
        serial = self.data("build", "--rebuild", "-j", "1")
        self.assertEqual(serial["timings"]["unitsReleasedBeforeAllPch"], 0)
        # Once all sources depend on a single broken prerequisite, its failure
        # must wake waiting compiler workers and linkers.
        project.write_text(
            project.read_text().split("[[native.precompile]]")[0]
            + '[native.precompile]\nheaders = ["slow.hpp", "quick.hpp"]\n'
        )
        self.save("slow.hpp", '#error "broken prerequisite"\n')
        result = self.cmd("build", "-j", "3", status=1)
        self.assertIn("broken prerequisite", result.stderr)
        self.save("slow.hpp", "#define SLOW 1\n")
        self.cmd("run", "-j", "3")

    def test_46_header_undo_and_editor(self):
        self.save(
            "cx.toml",
            """[package]
name = "reversal"
[native]
kind = "app"
sources = ["left.cpp", "right.cpp", "main.cpp"]
[[native.precompile]]
headers = ["left.hpp"]
sources = ["left.cpp"]
[[native.precompile]]
headers = ["right.hpp"]
sources = ["right.cpp"]
""",
        )
        leaf = self.save(
            "left.cpp",
            """#ifdef EDITOR_EXPECTED
static_assert(LEFT == EDITOR_EXPECTED);
#endif
int left(){return LEFT;}
""",
        )
        self.save("right.hpp", "#define RIGHT 7\n")
        self.save("right.cpp", "int right(){return RIGHT;}\n")
        self.save("main.cpp", "int left();int right();int main(){return left()+right()!=18;}\n")
        for cc in ("gcc", "clang"):
            flags = ["--compiler", cc, "-j", "3"]
            header = self.save("left.hpp", "#define LEFT 11\n")
            base = self.data("build", *flags)
            app = Path(base["outputs"]["reversal"])
            expected = hashlib.sha256(app.read_bytes()).hexdigest()
            header.write_text("#define LEFT 19\n")
            changed = self.data("build", *flags)
            self.assertEqual(changed["compiled"], 1)
            self.assertNotEqual(expected, hashlib.sha256(app.read_bytes()).hexdigest())
            header.write_text("#define LEFT 11\n", newline="\n")
            back = self.data("build", *flags)
            self.assertEqual(back["compiled"], 0)
            self.assertEqual(hashlib.sha256(app.read_bytes()).hexdigest(), expected)
            (recalled,) = [entry for entry in back["precompiledHeaders"] if entry["recalledInputs"]]
            self.assertTrue(recalled["cached"])
            self.assertFalse(recalled["binaryChecked"])
            # Replay the editor command independently while the on-disk PCH
            # still belongs to the previous edit.
            commands = json.loads((self.cwd / ".cx/compile_commands.json").read_text())
            record = next(entry for entry in commands if Path(entry["file"]) == leaf)
            argv = record["arguments"]
            self.assertNotIn("-include-pch", argv)
            argv[argv.index("-o") + 1] = str(self.arena / "editor.o")
            self.cmd(*argv[1:], "-DEDITOR_EXPECTED=11", tool=argv[0], cwd=record["directory"])
            # A later real compile has to validate or rebuild the binary PCH.
            original = leaf.read_text()
            leaf.write_text(original + "static_assert(LEFT == 11);\n")
            checked = self.data("build", *flags)
            self.assertEqual(checked["compiled"], 1)
            self.assertTrue(any(item["binaryChecked"] for item in checked["precompiledHeaders"]))
            self.cmd("run", *flags)
            leaf.write_text(original)

    def test_47_portable_observation_and_overlay(self):
        self.save("cx.toml", '[package]\nname = "screen"\nexports = ["screen"]\n')
        source = self.save(
            "src/compute.cppm",
            'module;\n#include <cstdio>\nexport module screen;\n'
            'export int sample(){ auto f=std::fopen("assets/test.bin","rb");'
            ' if(!f)return -1; auto c=std::fgetc(f); std::fclose(f); return c+1; }\n',
        )
        sample = self.save("assets/test.bin", "A\0z")
        self.save("assets/private.txt", "not for distribution")
        old = self.data("evidence", "scenario", "pin", "issue", "sample()", "--input", "assets/test.bin",
                        "--expect", "65", "--sandbox", status=1)
        self.assertEqual(old["actual"], 66)
        self.assertEqual(old["status"], "failed")
        with_file, without_file = self.arena / "shared.json", self.arena / "redacted.json"
        self.cmd("evidence", "scenario", "export", "issue", "--evidence", "--out", without_file)
        self.cmd("evidence", "scenario", "export", "issue", "--evidence", "--out", with_file, "--attach",
                 "assets/private.txt", status=1)
        sharing = self.data("evidence", "scenario", "export", "issue", "--evidence", "--at", "1",
                            "--out", with_file, "--attach", "assets/test.bin")
        self.assertNotIn(str(self.cwd), with_file.read_text())
        self.assertNotIn("private.txt", with_file.read_text())
        self.assertNotIn("stderr", with_file.read_text())
        self.assertFalse(json.loads(without_file.read_text())["attachments"])
        self.assertEqual(sharing["sha256"], hashlib.sha256(with_file.read_bytes()).hexdigest())
        sample.write_bytes(b"B")
        self.cmd("evidence", "scenario", "replay", "issue", status=1)
        self.assertEqual(len(self.data("evidence", "scenario", "history", "issue")), 1)
        client = self.arena / "new"
        (client / "src").mkdir(parents=True)
        shutil.copy(self.cwd / "cx.toml", client)
        shutil.copy(source, client / "src")
        self.cmd("evidence", "scenario", "import", without_file, cwd=client)
        unavailable = self.data("evidence", "scenario", "verify", "issue", status=1, cwd=client)
        self.assertEqual(unavailable["status"], "not-run")
        self.assertIsNone(unavailable["current"])
        self.assertEqual(unavailable["inputs"]["assets/test.bin"], "missing")
        self.cmd("evidence", "scenario", "forget", "issue", cwd=client)
        altered = self.arena / "broken.json"
        doc = json.loads(with_file.read_text())
        doc["observation"]["actual"] = 65
        altered.write_text(json.dumps(doc))
        self.cmd("evidence", "scenario", "import", altered, cwd=client, status=1)
        self.cmd("evidence", "scenario", "import", with_file, "--sha256", "0" * 64, cwd=client, status=1)
        imported = self.data("evidence", "scenario", "import", with_file, "--sha256", sharing["sha256"], cwd=client)
        self.assertFalse(imported["executed"])
        again = self.data("evidence", "scenario", "verify", "issue", "--reproduce", cwd=client)
        self.assertTrue(again["failureReproduced"])
        self.assertEqual(again["current"]["status"], "failed")
        patch = {"src/compute.cppm": source.read_text().replace("c+1", "c")}
        page = self.arena / "compare.html"
        fixed = self.data("evidence", "scenario", "verify", "issue", "--overlay", "-", "--full", "--out", page,
                          cwd=client, stdin=json.dumps(patch))
        self.assertTrue(fixed["ok"])
        self.assertEqual(fixed["delta"]["actual"]["before"], 66)
        self.assertEqual(fixed["current"]["actual"], 65)
        self.assertEqual(fixed["fullBuild"]["status"], "passed")
        self.assertIn("Required value", page.read_text())
        self.assertEqual((client / "src/compute.cppm").read_bytes(), source.read_bytes())
        self.assertFalse((client / "cx.lock").exists())
        self.assertFalse((client / "assets/test.bin").exists())
        self.assertEqual(self.data("evidence", "scenario", "history", "issue", cwd=client), [])
        self.cmd("evidence", "scenario", "verify", "issue", "--overlay", "-", cwd=client, status=1,
                 stdin=json.dumps({"../escape.cpp": "bad"}))
        self.cmd("evidence", "scenario", "verify", "issue", "--overlay", "-", cwd=client, status=1,
                 stdin=json.dumps({"cx.toml": "bad"}))

    def test_48_live_scenario_scope_and_service(self):
        self.save("cx.toml", '[package]\nname = "pixel"\nexports = ["pixel", "menu"]\n')
        main = self.save("src/pixel.cppm", "export module pixel;\nexport int decode(long){return 7;}\n")
        # Even preprocessing the menu fails. It is not imported by the pinned call.
        self.save("src/menu.cppm", 'export module menu;\n#error menu is unfinished\n')
        baseline = self.data("evidence", "scenario", "pin", "one", "decode(1)", "--import", "pixel", "--compiler",
                             "clang", "--expect", "7", "--sandbox")
        self.assertEqual(baseline["omitted"], ["src/menu.cppm"])
        self.assertTrue(baseline["calls"])
        fixed = {"src/pixel.cppm": main.read_text() + "export int decode(int){return 7;}\n"}
        first = self.data("evidence", "scenario", "preview", "one", "--full", "--overlay", "-",
                          status=1, stdin=json.dumps(fixed))
        self.assertEqual(first["status"], "passed")
        self.assertEqual(first["fullBuild"]["status"], "failed")
        self.assertFalse(first["ok"])
        self.assertEqual(first["bindingVerdict"], "changed")
        self.assertFalse(first["delta"]["actual"]["changed"])
        method = "cx/v1/scenario/preview"
        def req(i, version, files):
            return json.dumps({"jsonrpc": "2.0", "id": i, "method": method, "params": {
                "name": "one", "version": version, "files": files}})
        start = req(1, 2, fixed)
        denied = self.cmd("ide", "serve", stdin=start+"\n")
        self.assertIn("error",json.loads(denied.stdout))
        stream = [start, req(2, 1, {}), req(3, 3, {"src/pixel.cppm": "export module pixel;\nbad type;\n"}),
                  req(4, 4, {}), json.dumps({"jsonrpc":"2.0", "id":5, "method":"cx/v1/metadata",
                                            "params":{"files":fixed}})]
        rpc = self.cmd("ide", "serve", "--allow-preview", "one", stdin="\n".join(stream)+"\n")
        a,b,c,d,e = [json.loads(t) for t in rpc.stdout.splitlines()]
        self.assertEqual(a["result"]["version"], 2)
        self.assertEqual(a["result"]["current"]["actual"], 7)
        self.assertIn("error", b)
        self.assertEqual(c["result"]["status"], "not-run")
        self.assertIsNone(c["result"]["current"])
        self.assertEqual(c["result"]["reference"]["actual"], 7)
        self.assertEqual(d["result"]["bindingVerdict"], "same")
        self.assertEqual(e["result"]["freshness"]["unsaved"], ["src/pixel.cppm"])
        self.assertEqual(len(self.data("evidence", "scenario","history","one")), 1)
        self.assertNotIn("decode(int)", main.read_text())

    def test_49_automation_surface_and_errors(self):
        catalog = json.loads(self.cmd("--json", "--help").stdout)
        commands = {row["name"]: row for row in catalog["commands"]}
        self.assertGreater(len(commands), 50)
        self.assertEqual({k for k,v in commands.items() if not v["json"]},
                         {"serve","lsp","mcp","dap","repl","debug"})
        for command, row in commands.items():
            detail = self.data(command, "--help")
            self.assertEqual([row], detail["commands"])
            names = [n for item in row["options"] for n in item["names"]]
            self.assertEqual("--json" in names, row["json"], command)
        self.assertEqual(self.data("--version")["name"], "cx")
        self.assertEqual(self.data("check", "--bogus", status=None)["error"]["code"], "arguments")
        self.assertEqual(self.data("no-such-command", status=None)["format"], "cx-error/1")
        self.assertEqual(self.data("check", status=1)["ok"], False)
        self.assertEqual(self.data("repl",status=1)["error"]["code"], "arguments")
        self.assertEqual(self.data("tool", "eval", "6 * 7")["rendered"], "42")
        self.save("ok.cpp","int main(){}\n")
        checked = self.data("check", "ok.cpp")
        self.assertTrue(checked["ok"])
        self.assertTrue(checked["units"][0]["syntaxOnly"])
        project = self.data("init", "json_app")
        self.assertIn("cx.toml", project["files"])
        src = self.save("src/main.cpp","int main(){ return unknown_value; }\n")
        first = self.data("fmt", "--check",status=1)
        self.assertEqual(first["files"][0]["file"], "src/main.cpp")
        self.assertEqual(first["written"],0)
        self.assertEqual(self.data("fmt")["written"],1)
        self.assertTrue(self.data("fmt","--check")["ok"])
        bad = self.data("check",status=1)
        self.assertEqual(bad["exitCode"],1)
        self.assertTrue(any(d.get("source","").endswith("main.cpp") and d["line"]==1 for d in bad["diagnostics"]))
        self.assertIn("error",self.data("build",status=1))
        src.write_text('#include <cstdio>\nint main(int n, char** v){std::printf("%d|%s|%c",n,v[1],std::getchar());'
                       'std::fputs("err",stderr);return 7;}\n')
        result = self.cmd("--json","run","--","--json",status=7,stdin="Z")
        doc=json.loads(result.stdout)
        self.assertEqual((doc["exitCode"],doc["stdout"],doc["stderr"]),(7,"2|--json|Z","err"))
        self.assertEqual(self.cmd("run","--","--json",status=7,stdin="Y").stdout,"2|--json|Y")
        src.write_text('#include <cstdio>\nint main(){std::putchar(255);}\n')
        self.assertEqual(self.data("run")["stdoutEncoding"], "base64")

    def test_50_json_resolution_and_multi_target(self):
        # This test deliberately repins to GCC, which cannot enforce CXC safety.
        created = self.data("new","world","--workspace","--safety","legacy")
        self.assertEqual(created["kind"],"workspace")
        self.cwd /= "world"
        preview=self.data("add","bcr:fmt","--dry-run")
        self.assertFalse(preview["applied"])
        self.assertFalse((self.cwd / ".cx").exists())
        self.assertFalse((self.cwd / "cx.lock").exists())
        self.assertEqual(preview["resolved"]["cx-index:fmt"],"12.2.1")
        pinned=self.data("toolchain", "pin","gcc")
        self.assertIn("lockSha256",pinned)
        real=self.data("add","bcr:fmt")
        self.assertEqual(real["resolved"],preview["resolved"])
        self.assertTrue(real["applied"])
        self.assertIn("fmt",real["origin"])
        self.assertGreater(self.data("registry", "index","check")["releases"],0)
        keys=self.data("lock","--workspace","--dev")
        self.assertIn("cx-index:fmt",keys["sources"])
        graph=self.data("pkg", "tree","--workspace","--locked","--offline")
        self.assertTrue(graph["packages"]["cx-index:fmt"]["matchesLock"])
        why=self.data("pkg", "why","fmt")
        self.assertIn(["app","cx-index:fmt"],why["paths"])
        self.assertEqual(next(e for e in why["edges"] if e["to"]=="cx-index:fmt")["constraint"],"12.2.1")
        self.assertEqual(self.data("pkg", "why","other",status=1)["error"]["code"],"why")
        self.assertTrue(self.data("update","fmt","--dry-run")["dryRun"])
        bundle=self.data("pkg", "fetch","--locked","--offline","--out",self.arena/"kit")
        self.assertEqual(bundle["bundle"]["sha256"],hashlib.sha256((self.arena/"kit/bundle.json").read_bytes()).hexdigest())
        self.assertTrue(self.data("pkg", "fetch","--from",self.arena/"kit")["locked"])
        self.assertFalse(self.data("remove","fmt","--dry-run")["applied"])
        self.assertTrue(self.data("remove","fmt")["applied"])
        root=self.cwd/"cx.toml"
        root.write_text(root.read_text()+f'\n[release]\n{HOST}=["app"]\nwasm32-wasi=["app"]\n')
        matrix=self.data("build","--all-targets",status=1)
        self.assertEqual((matrix["passed"],matrix["failed"]),(1,1))
        items={i["target"]:i for i in matrix["targets"]}
        self.assertIn("build",items[HOST])
        self.assertEqual(items["wasm32-wasi"]["status"],"blocked")

    def test_51_json_watch_and_dev(self):
        import queue, threading
        self.cmd("init","auto")
        row=self.data("dev", "watch","--once")
        self.assertTrue(row["ok"])
        self.assertEqual(row["steps"][0]["command"],"build")
        self.assertEqual(row["applicationOutput"],"stderr")
        with subprocess.Popen([CX,"check","--watch","--json"],cwd=self.cwd,env=self.env,
                              stdout=subprocess.PIPE,stderr=subprocess.DEVNULL,text=True) as proc:
            try:
                responses=queue.Queue()
                def pump():
                    for line in proc.stdout:
                        responses.put(line)
                threading.Thread(target=pump,daemon=True).start()
                def event():
                    return json.loads(responses.get(timeout=45))
                a=event()
                self.assertTrue(a["ok"])
                self.save("src/main.cpp","int main(){bad_token;}\n")
                b=event()
                self.assertFalse(b["ok"])
                self.assertEqual(b["steps"][0]["result"]["format"], "cx-error/1")
                self.save("src/main.cpp","int main(){}\n")
                c=event()
                self.assertTrue(c["ok"])
                self.assertGreater(c["revision"],b["revision"])
            finally:
                proc.terminate()
                proc.wait(timeout=12)

    def test_52_ready_modules_and_causal_history(self):
        self.cmd("init","pipeline")
        self.save("src/idle.cppm","export module idle;\nexport int other(){return 0;}\n")
        impl=self.save("src/impl.cppm","export module impl;\nexport int value(){return 7;}\n")
        self.save("src/api.cppm","export module api;\nexport import impl;\n")
        self.save("src/main.cpp","import api;\nint main(){return value()!=7;}\n")
        wrapper=self.arena/"observe-gcc"
        wrapper.write_text("""#!/usr/bin/env python3
import os,sys,time
from pathlib import Path
args=sys.argv[1:]
signal=Path(__file__).parent/'api-started'
if '-c' in args:
    names={Path(s).name for s in args}
    if 'api.cppm' in names: signal.touch()
    if 'idle.cppm' in names:
        deadline=time.monotonic()+10
        while not signal.exists():
            if time.monotonic()>deadline:raise RuntimeError("blocked on an unrelated interface")
            time.sleep(.01)
os.execvp('g++',['g++',*args])
""")
        wrapper=self.helper(wrapper)
        self.env["CX_CXX"]=str(wrapper)
        cold=self.data("build","-j","2","--compiler","gcc")
        self.assertEqual(cold["compiled"],4)
        self.assertEqual(cold["timings"]["scheduler"],"ready-critical-depth")
        stages={u["module"]:u["schedule"] for u in cold["units"]}
        self.assertLess(stages["api"]["startUs"],stages["idle"]["endUs"])
        self.assertGreaterEqual(stages["api"]["startUs"],stages["impl"]["endUs"])
        self.assertGreaterEqual(stages[""]["startUs"],stages["api"]["endUs"])
        slow=self.data("pkg", "why","slow")
        self.assertEqual(slow["waits"]["measuredUnits"],4)
        self.assertFalse(slow["hasBaseline"])
        critical=slow["criticalPath"]
        self.assertTrue(critical["nodes"][-1]["id"].startswith("link/"))
        self.assertEqual(critical["microseconds"],sum(n["microseconds"] for n in critical["nodes"]))
        self.assertLessEqual(critical["microseconds"],cold["timings"]["buildUs"])
        impl.write_text("export module impl;\nexport int value(){return 8;}\n")
        self.data("build","-j","2","--compiler","gcc")
        history=self.data("pkg", "why","rebuild","main.cpp")
        self.assertEqual(len(history["units"]),1)
        changed=history["units"][0]["id"]
        self.assertIn("imported-module",history["causes"][changed]["changed"])
        mid,=history["causes"][changed]["upstream"]
        start,=history["causes"][mid]["upstream"]
        self.assertIn("sourceSha256",history["causes"][start]["changed"])
        self.assertTrue(mid.endswith("api.cppm"))
        impl.write_text("export module impl;\nexport int value(){return broken;}\n")
        self.cmd("build","-j","2","--compiler","gcc",status=1)
        self.assertEqual(self.data("pkg", "why","rebuild","main.cpp"),history)
        self.data("pkg", "why","slow","absent",status=1)
        self.assertIn("critical path",self.cmd("pkg", "why","slow").stdout)

    def test_53_audit_poison_repair_and_diagnostics(self):
        self.cmd("init","article")
        main=self.save("src/main.cpp","#warning retained_warning\nint main(){return 0;}\n")
        cold=self.data("check")
        warm=self.data("check")
        self.assertEqual(warm["cached"],1)
        self.assertEqual(warm["diagnostics"],cold["diagnostics"])
        self.assertEqual(warm["units"][0]["diagnosticSource"],"cache")
        self.assertIn("retained_warning",warm["diagnostics"][0]["message"])
        self.assertEqual(warm["diagnostics"][0]["severity"],"warning")
        build=self.data("build")
        self.assertEqual(build["diagnostics"],cold["diagnostics"])
        ordinary=self.data("evidence", "audit","--out",self.arena/"report")
        self.assertTrue(ordinary["ok"])
        self.assertEqual((ordinary["incremental"]["cached"],ordinary["clean"]["compiled"]),(1,1))
        self.assertEqual(json.loads((self.arena/"report"/"report.json").read_text()),ordinary)
        self.assertEqual((self.arena/"report"/"clean.json").read_bytes(),
                         (self.arena/"report"/"incremental.json").read_bytes())
        self.data("evidence", "audit","--out",self.arena/"report",status=1)
        obj=Path(build["units"][0]["object"])
        receipt=Path(str(obj)+".json")
        stamp=json.loads(receipt.read_text())
        # Model a bad reuse decision even though the cached object matches its local receipt.
        subprocess.run(["g++","-x","c++","-","-c","-o",str(obj)],input=b"int main(){return 42;}",check=True)
        stamp["digests"][0]=hashlib.sha256(obj.read_bytes()).hexdigest()
        receipt.write_text(json.dumps(stamp))
        bad=self.data("evidence", "audit",status=1)
        self.assertEqual(bad["status"],"diverged")
        self.assertEqual(bad["firstDifference"]["section"],"units")
        self.assertTrue(bad["firstDifference"]["path"].endswith("objectSha256"))
        self.assertTrue(Path(bad["evidence"],"incremental.json").is_file())
        fixed=self.data("evidence", "audit","--repair")
        self.assertEqual(fixed["status"],"repaired")
        self.assertTrue(fixed["repair"]["equivalent"])
        self.assertEqual(self.data("evidence", "audit")["status"],"passed")
        self.cmd("run")
        main.write_text("int main(){return broken;}\n")
        failed=self.data("evidence", "audit",status=1)
        self.assertEqual(failed["error"]["code"],"compiler")
        self.assertEqual(failed["diagnostics"][0]["line"],1)

    def test_54_audit_overload_constraints_and_tests(self):
        self.cmd("init","select")
        src=self.save("src/main.cpp","")
        self.save("tests/smoke.cpp",'#include <cstdio>\nint main(){puts("yes");}\n')
        flags=["audit","--semantic","--tests"]
        def run(extra,folder):
            src.write_text("long choose(long x){return x;}\n"+extra+"\nint main(){return choose(0);}\n")
            to=self.arena/folder
            data=self.data(*flags,"--out",to)
            self.assertTrue(data["equivalent"])
            self.assertEqual(data["clean"]["passed"],1)
            self.assertEqual(data["incremental"]["passed"],1)
            facts=json.loads((to/"incremental.json").read_text())
            self.assertTrue(facts["semantic"]["calls"])
            self.assertTrue(next(iter(facts["tests"].values()))["stdoutSha256"])
            return facts["semantic"]["calls"][0]
        initial=run("","initial")
        constrained=run("template<class T> requires (sizeof(T)==64) int choose(T){return 2;}","limited")
        selected=run("int choose(int x){return x;}","selected")
        self.assertEqual(initial["usr"],constrained["usr"])
        self.assertNotEqual(initial["usr"],selected["usr"])
        self.save("tests/smoke.cpp","int main(){return 2;}\n")
        red=self.data(*flags,status=1)
        self.assertEqual(red["status"],"failed")
        self.assertTrue(red["equivalent"])
        self.assertEqual(red["clean"]["failed"],1)
        self.data("evidence", "audit","--semantic","--compiler","gcc",status=1)

    def test_55_host_target_resolution_and_frozen_replay(self):
        index=self.arena/"host-index"
        self.env["CX_INDEX"]=str(index)
        project=self.cwd
        for version in [1,2]:
            self.cwd=index/"sources"/f"v{version}"
            self.cwd.mkdir(parents=True)
            self.save("cx.toml",f'[package]\nname="shared"\nversion="{version}.0.0"\nexports=["shared"]\n')
            self.save("src/lib.cppm",f'export module shared;\nexport int identify(){{return {version};}}\n')
            self.cmd("registry", "index","add","--owner","demo","--project",f"v{version}","--index-dir",index)
        self.cwd=project
        self.save("cx.toml",'[workspace]\ndefault="app"\n[workspace.members]\napp="app"\nmakecode="tools/gen"\n')
        self.save("app/cx.toml",'''[package]
name = "app"
version = "1.0.0"
[dependencies]
shared = "^2.0.0"
[build-dependencies]
makecode = "workspace"
[generate.autogen]
tool = "makecode"
inputs = ["constants.txt"]
output = "generated/api.cppm"
provides = "autogen"
cache = true
''')
        self.save("app/constants.txt","base\n")
        self.save("app/src/main.cpp","import shared;\nimport autogen;\nint main(){return identify()!=2 || host_value()!=1;}\n")
        self.save("tools/gen/cx.toml",'[package]\nname="emitter"\nversion="1.0.0"\n[dependencies]\nshared="^1.0.0"\n')
        self.save("tools/gen/src/main.cpp",'''import shared;
#include <cstdio>
int main(int n,char**args){
    auto f=std::fopen(args[n-1],"wb");
    if (!f) return 1;
    std::fprintf(f,"export module autogen;\\nexport int host_value(){return %d;}\\n",identify());
    return std::fclose(f);
}
''')
        plan=self.data("project", "plan")
        self.assertEqual(plan["packages"]["cx-index:shared"]["config"]["version"],"2.0.0")
        self.assertEqual(plan["packages"]["host:cx-index:shared"]["config"]["version"],"1.0.0")
        self.assertFalse((project/".cx").exists())
        self.data("pkg", "fetch")
        frozen=(project/"cx.lock").read_bytes()
        self.env["CX_INDEX"]=str(self.arena/"no-index")
        self.cmd("run","--locked","--offline","--allow-tools")
        tree=self.data("pkg", "tree","--locked","--offline")
        self.assertTrue(tree["packages"]["host:cx-index:shared"]["matchesLock"])
        self.assertEqual((project/"cx.lock").read_bytes(),frozen)
        audit=self.data("evidence", "audit","--locked","--offline","--allow-tools")
        self.assertTrue(audit["equivalent"])

    def test_56_preview_inputs_and_unsupported_target(self):
        self.aurora()
        trap=self.arena/"compiler-trap"
        marker=self.arena/"started"
        trap.write_text(f"#!/bin/sh\ntouch '{marker}'\nexit 1\n")
        if WINDOWS:
            trap.write_text("from pathlib import Path\nPath(__file__).with_name('started').touch()\nraise SystemExit(1)\n")
        trap=self.helper(trap)
        preview=self.data("project", "plan",env={"CX_CXX":str(trap)})
        self.assertEqual(preview["format"],"cx-plan/1")
        self.assertEqual(preview["status"],"permission-required")
        self.assertTrue(preview["readOnly"])
        self.assertFalse(marker.exists())
        self.assertFalse((self.cwd/".cx").exists())
        self.assertFalse((self.cwd/"cx.lock").exists())
        self.assertEqual(preview["permissions"][0]["flag"],"--allow-tools")
        self.assertEqual(preview["permissions"][0]["network"],"denied")
        self.assertIn("assets/ramp.txt",[f["file"] for f in preview["inputs"]])
        seen=set()
        for task in preview["tasks"]:
            self.assertTrue(set(task["needs"])<=seen,task)
            seen.add(task["id"])
        self.assertIn("generate/viewer/displayLUT",seen)
        (self.cwd/"apps/viewer/assets/ramp.txt").unlink()
        unavailable=self.data("project", "plan")
        self.assertEqual(unavailable["status"],"blocked")
        self.assertIn("ramp.txt",str(unavailable["blockers"]))
        self.save("apps/viewer/assets/ramp.txt","xx\n")
        self.data("lock")
        self.data("project", "plan","--locked")
        self.save("apps/viewer/cx.flags.toml","[diagnostics]\nstrict=true\n")
        self.assertEqual(self.data("project", "plan","--locked",status=1)["error"]["code"],"locked")
        self.save("cx.toml",'[workspace]\ndefault="viewer"\n[workspace.members]\nviewer="apps/viewer"\n[release]\nlinux-x64=["viewer"]\nwindows-x64-gnu=["viewer"]\n')
        self.save("apps/viewer/cx.toml",'[package]\nname="viewer"\nversion="1.0.0"\n[platform]\nos=["'+("windows" if WINDOWS else "linux")+'"]\n')
        self.save("apps/viewer/src/main.cpp","int main(){}\n")
        matrix=self.data("build","--all-targets",status=1)
        self.assertEqual((matrix["passed"],matrix["failed"]),(1,1))
        self.assertIn("platform.os",str(matrix["targets"]))
        self.save("apps/viewer/cx.toml",'[package]\nname="viewer"\nversion="1.0.0"\n[dependencies]\nfmt="12.2.1"\n')
        gap=self.data("project", "plan",env={"CX_SOURCE_ROOT":str(self.arena/"no-checkout")})
        self.assertEqual(gap["status"],"blocked")
        self.assertEqual(gap["downloads"][0]["id"],"cx-index:fmt")
        self.assertEqual(len(gap["downloads"][0]["sha256"]),64)

    def test_57_application_distribution_and_isolated_smoke(self):
        import tarfile
        self.save("cx.toml",'[package]\nname="delivered"\nversion="1.0.0"\nresources=["assets/hello.txt"]\n')
        self.save("assets/hello.txt","read from payload\n")
        source=self.save("src/main.cpp",r'''#include <fstream>
#include <iostream>
int main(int n,char **v) {
    if(n!=2 || std::string(v[1])!="--json") return 2;
    std::ifstream file("resources/assets/hello.txt");
    if(!file) return 3;
    std::cout << file.rdbuf();
}''')
        out=self.arena/"install"
        expected=self.arena/"expected"
        expected.write_text("read from payload\n")
        args=["pack","--json","--out",out,"--smoke","--expect-stdout",expected,
              "--split-debug","--static-runtime","--timeout","15"]
        dry=json.loads(self.cmd(*args,"--dry-run","--","--json").stdout)
        self.assertEqual(dry["verification"]["exitCode"],0)
        self.assertFalse(out.exists())
        release=json.loads(self.cmd(*args,"--","--json").stdout)
        self.assertNotIn("libstdc++.so.6", release["runtimeLibraries"])
        self.assertTrue(release["verification"]["expectedStdoutChecked"])
        archive=Path(release["archive"]["path"])
        self.assertEqual(release["verification"]["archiveSha256"],release["archive"]["sha256"])
        original=archive.read_bytes()
        with tarfile.open(archive) as tar:
            names = {name.removeprefix("./"):name for name in tar.getnames()}
            self.assertIn("debug/delivered.exe.debug" if WINDOWS else "debug/delivered.debug", names)
            self.assertIn("resources/assets/hello.txt",names)
            self.assertIn("bin/delivered.exe" if WINDOWS else "bin/delivered",names)
            for name,item in release["files"].items():
                self.assertEqual(item["sha256"],hashlib.sha256(tar.extractfile(names[name]).read()).hexdigest())
        expected.write_text("wrong\n")
        failed=json.loads(self.cmd(*args,"--","--json",status=1).stdout)
        self.assertEqual(failed["error"]["code"],"smoke")
        self.assertEqual(archive.read_bytes(),original)
        source.write_text('#include <cstdio>\nint main(){return std::fopen("'+(self.cwd/'cx.toml').as_posix()+'","r")?0:7;}\n')
        denied=self.data("pkg", "pack","--smoke","--out",out,status=1)
        self.assertIn("exit 7",denied["error"]["message"])
        self.assertEqual(archive.read_bytes(),original)

    def test_58_remote_transport_and_policy(self):
        import shlex
        self.cmd("init","distant")
        self.save("src/main.cpp","int main(){return 0;}\n")
        self.save("tests/ok.cpp","int main(){return 0;}\n")
        self.save(".env","UNSHARED=local-only\n")
        self.cmd("lock","--dev")
        other=self.arena/"agent"
        shutil.copytree(self.cwd,other,ignore=shutil.ignore_patterns(".cx",".env"))
        via=self.arena/"transport"
        marker=self.arena/"invocations"
        def serve(policy):
            if WINDOWS:
                via.write_text("from pathlib import Path\nimport subprocess\n"
                               f"Path({str(marker)!r}).touch()\n"
                               f"raise SystemExit(subprocess.call([{str(CX)!r},'worker','--json','-v',*{policy.split()!r}],cwd={str(other)!r}))\n")
                return
            via.write_text("#!/bin/sh\nset -e\ncd "+shlex.quote(str(other))+"\ntouch "+shlex.quote(str(marker))+
                           "\nexec "+shlex.quote(str(CX))+" worker --json "+policy+"\n")
            via.chmod(0o700)
        serve("")
        flags=["--via",self.helper(via) if WINDOWS else via]
        request=self.data("remote","build","--dry-run",*flags)
        self.assertNotIn(str(self.cwd),json.dumps(request))
        self.assertNotIn("int main",json.dumps(request))
        self.assertNotIn("local-only",json.dumps(request))
        self.assertFalse(marker.exists())
        denied=self.data("remote","build",*flags,status=1)
        self.assertEqual(denied["error"]["code"],"permission")
        self.assertFalse((other/".cx").exists())
        self.assertTrue(marker.exists())
        serve("--allow-build")
        built=self.data("remote","build",*flags)
        self.assertTrue(built["ok"])
        self.assertEqual(built["compiled"],1)
        self.assertNotIn("data",built["artifacts"]["distant"])
        warm=self.data("remote","build",*flags)
        self.assertEqual(warm["cached"],1)
        self.assertTrue(self.data("remote","check",*flags)["ok"])
        dest=self.arena/"download"
        self.data("remote","build","--out",dest,*flags,status=1)
        self.assertFalse(dest.exists())
        self.data("remote","test",*flags,status=1)
        serve("--allow-build --allow-tests --allow-artifacts")
        tests=self.data("remote","test",*flags)
        self.assertEqual(tests["passed"],1)
        result=self.data("remote","build","--out",dest,*flags)
        file=dest/"distant"
        self.assertEqual(hashlib.sha256(file.read_bytes()).hexdigest(),result["artifacts"]["distant"]["sha256"])
        if WINDOWS:
            self.assertFalse(file.with_suffix(".exe").exists())
            self.assertTrue(file.read_bytes().startswith(b"MZ"))
        else:
            self.assertFalse(os.access(file,os.X_OK))
        self.assertNotIn("data",result["artifacts"]["distant"])
        self.assertFalse((self.cwd/".cx"/"worker").exists())
        (other/"src/main.cpp").write_text("int main(){return 42;}\n")
        self.assertEqual(self.data("remote","build",*flags,status=1)["error"]["code"],"stale")
        request["action"]="run"
        self.assertEqual(self.data("worker","--allow-build",stdin=json.dumps(request),status=1)["error"]["code"],"permission")
        request["action"]="build"
        request["package"]="--allow-tools"
        self.data("worker","--allow-build",stdin=json.dumps(request),status=1)
        via.write_text("print('{}')\n" if WINDOWS else "#!/bin/sh\necho '{}'\n")
        self.data("remote","build",*flags,status=1)

    def test_59_call_serializers_and_numeric_evidence(self):
        self.save("cx.toml",'[package]\nname="values"\nexports=["values"]\n')
        self.save("src/values.cppm",'''export module values;
export constexpr bool enabled(){return true;}
export constexpr long long negative(){return -9223372036854775807LL-1;}
export constexpr unsigned long long large(){return 18446744073709551615ULL;}
export constexpr double fraction(){return 0.1;}
export constexpr const char* label(){return "abc";}
export struct Color{unsigned r,g,b,a;};
export constexpr Color pixel(){return {1,2,3,4};}
''')
        for family in ("gcc","clang"):
            for expression,expected,serializer in [
                ("enabled()",True,"compact"),
                ("negative()",-(1<<63),"compact"),
                ("large()",(1<<64)-1,"compact"),
                ("fraction()",0.1,"compact"),
                ("pixel()",[1,2,3,4],"compact"),
                ("label()","abc","general"),
            ]:
                with self.subTest(family=family,expr=expression):
                    data=self.data("evidence", "call",expression,"--evaluation","both","--compiler",family,
                                   "--expect",json.dumps(expected),"--sandbox")
                    self.assertEqual(data["serializer"],serializer)
                    self.assertEqual(data["actual"],expected)
                    self.assertEqual(data["constant"],expected)
                    self.assertEqual(data["constantMatchesRuntime"],True)
                    if family=="clang":
                        self.assertIn(expression,[c["expression"] for c in data["calls"]])
            again=self.data("evidence", "call","label()","--evaluation","both","--compiler",family)
            self.assertEqual(again["serializer"],"general")
            self.assertEqual(again["actual"],"abc")
        bad=self.data("evidence", "call","not_a_function()","--compiler","gcc",status=1)
        self.assertEqual(bad["error"]["code"],"compiler")

    def test_60_affected_does_not_skip_unknown_dependencies(self):
        self.cmd("init","files")
        self.save("tests/live.cpp",'''#include <cstdio>
int main() {
    auto f=std::fopen("dynamic.dat","rb");
    return !f || std::fgetc(f)!='a';
}
''')
        file=self.save("dynamic.dat","a")
        self.assertEqual(self.data("test")["passed"],1)
        file.write_text("b")
        failed=self.data("test","--affected",status=1)
        self.assertEqual(failed["skipped"],0)
        self.assertEqual(failed["failed"],1)
        self.assertIn("unbounded",str(failed["selection"]))
        file.write_text("a")
        self.assertEqual(self.data("test","--affected")["passed"],1)

    def git_commit(self, root, message, init=False):
        def git(*args):
            return self.cmd(*args, cwd=root, tool="git").stdout.strip()
        if init:
            git("init", "--quiet", "--initial-branch=main", "--template=")
        self.assertTrue(Path(git("rev-parse", "--show-toplevel")).samefile(root),
                        "refusing to stage anything outside the disposable fixture")
        git("add", "--all")
        git("-c", "user.name=CX tests", "-c", "user.email=cx@local.invalid",
            "-c", "commit.gpgSign=false", "-c", "core.hooksPath=/dev/null", "commit", "-q", "-m", message)
        return git("rev-parse", "HEAD")

    def git_library(self):
        consumer = self.cwd
        self.cwd = lib = self.arena / "libabc"
        self.save("cx.toml", '[package]\nname="libabc"\nversion="1.2.0"\nexports=["abc"]\n')
        self.save("src/a.cppm", "export module abc;\nexport int abc_value(){return 123;}\n")
        rev = self.git_commit(lib, "publish", init=True)
        self.cmd("tag", "v1.2.0", cwd=lib, tool="git")
        self.cwd = consumer
        self.cmd("init", "client")
        self.save("src/main.cpp",'import abc;\n#include <cstdio>\nint main(){std::printf("%d\\n",abc_value());}\n')
        return lib, rev

    def test_61_direct_git_lock_update_restore(self):
        lib, rev = self.git_library()
        manifest = self.cwd / "cx.toml"
        original = manifest.read_bytes()
        preview = self.data("add", "../libabc", "--ref", "main", "--dry-run")
        self.assertEqual(preview["upstream"]["git:libabc"]["provenance"]["commit"], rev)
        self.assertEqual(original, manifest.read_bytes())
        self.assertFalse((self.cwd / ".cx").exists())
        data = self.data("add", "libabc", "--git", "../libabc", "--ref", "main", "--as", "math")
        self.assertEqual(data["resolved"]["git:libabc"], "1.2.0")
        self.assertIn('math = {', manifest.read_text())
        self.assertEqual(self.data("pkg", "why", "math", "--locked", "--offline")["edges"][0]["alias"], "math")
        bundle = self.arena / "bundle"
        self.cmd("pkg", "fetch", "--locked", "--offline", "--out", bundle)
        lock = self.cwd / "cx.lock"
        before = lock.read_bytes()
        (lib / "src/a.cppm").write_text("export module abc;\nexport int abc_value(){return 456;}\n")
        (lib / "cx.toml").write_text((lib / "cx.toml").read_text().replace("1.2.0","1.3.0"))
        next_rev = self.git_commit(lib, "next")
        self.assertEqual(self.cmd("run", "--locked", "--offline").stdout, "123\n")
        self.data("update", "math", "--dry-run")
        self.assertEqual(before,lock.read_bytes())
        change = self.data("update", "math")
        self.assertIn(next_rev, json.dumps(change))
        self.assertEqual(self.cmd("run", "--locked", "--offline").stdout, "456\n")
        original = self.cwd
        for n in ["online","offline"]:
            self.cwd=self.arena/n
            shutil.copytree(original,self.cwd,ignore=shutil.ignore_patterns(".cx"))
            (self.cwd/"cx.lock").write_bytes(before)
            if n=="online":
                self.cmd("pkg", "fetch","--locked")
            else:
                lib.rename(self.arena/"gone")
                self.cmd("pkg", "fetch","--from",bundle)
            self.assertEqual(self.cmd("run","--locked","--offline").stdout,"123\n")
            self.assertEqual((self.cwd/"cx.lock").read_bytes(),before)
        self.cmd("remove", "math", "--offline")
        self.assertNotIn("libabc", (self.cwd/"cx.toml").read_text())

    def test_62_git_registry_link_and_single_project(self):
        lib, commit = self.git_library()
        team = self.arena / "team"
        self.data("registry", "manage", "init", team, "--name", "team")
        self.assertEqual(self.data("registry", "manage","check",team)["packages"], 0)
        args=("registry","link",lib,"--index-dir",team,"--owner","alice","--ref","v1.2.0")
        test=self.data(*args,"--dry-run")
        self.assertEqual(test["source"]["commit"],commit)
        self.assertEqual(self.data("registry", "manage","check",team)["packages"],0)
        released=self.data(*args)
        self.assertFalse(self.data(*args)["changed"])
        self.assertFalse((team/"sources").exists())
        self.assertEqual(self.data("registry", "manage","check",team,"--offline")["releases"],1)
        index_rev=self.git_commit(team,"index")
        using_local={"CX_INDEX":str(team)}
        self.cmd("add","libabc@1.2.0","--offline",env=using_local)
        self.assertEqual(self.cmd("run","--offline","--locked",env=using_local).stdout,"123\n")
        self.cmd("remove","libabc",env=using_local)
        self.data("registry", "manage","add","team","../team","--ref","main")
        self.data("registry", "manage","add","single","../libabc","--ref","v1.2.0")
        self.assertEqual(set(self.data("registry", "manage","list")["registries"]),{"team","single"})
        self.assertEqual(self.data("registry", "manage","sync","team","--offline")["registries"]["team"]["commit"],index_rev)
        for reg in ["team","single"]:
            pkg=reg+":libabc"
            found=self.data("pkg", "search","lib","--registry",reg,"--offline")
            self.assertEqual(found["packages"][0]["package"]["locator"],pkg+"@1.2.0")
            details=self.data("pkg", "info",pkg,"--offline")["package"]
            self.assertEqual(details["source"]["sha256"],released["source"]["sha256"])
            item=self.data("add",pkg+"@1.2.0","--offline")["upstream"][pkg]
            self.assertEqual(item["source"]["sha256"],released["source"]["sha256"])
            if reg=="team":
                self.assertEqual(item["provenance"]["commit"],index_rev)
                self.assertEqual(item["sourceProvenance"]["commit"],commit)
            self.assertEqual(self.cmd("run","--locked","--offline").stdout,"123\n")
            self.cmd("remove","libabc")
        self.data("registry", "manage","remove","single")
        self.assertEqual(set(self.data("registry", "manage","list")["registries"]),{"team"})
        self.cmd("registry", "manage","add","bcr",lib,status=1)
        self.cmd("registry", "manage","add","bad","https://user:password@invalid.example/repo.git",status=1)
        self.cmd("add",lib,"--ref","--upload-pack=should-fail",status=None)
        self.cmd("add",lib,"--path","../team",status=1)
        self.assertNotIn("password",(self.cwd/"cx.toml").read_text())
        (lib/"src/a.cppm").write_text("export module abc;\nexport int abc_value(){return 789;}\n")
        self.git_commit(lib,"illegally changed version")
        self.cmd("registry", "manage","link",lib,"--owner","alice","--index-dir",team,status=1)
        self.assertEqual(self.data("registry", "manage","check",team)["releases"],1)

    def archive_sample(self, path, entries):
        import zipfile
        path.parent.mkdir(parents=True, exist_ok=True)
        with zipfile.ZipFile(path, "w") as f:
            for key, value in entries.items():
                f.writestr(key, value)
        return path.read_bytes()

    def test_63_portable_upstream_adapters(self):
        import base64
        project=self.cwd
        self.cwd=reg=self.arena/"upstream"
        payload=self.archive_sample(reg/"api.zip",{
            "release/include/fancy/value.hpp":"#pragma once\ninline int answer(){return 41;}\n",
            "release/src/api.cpp":'#include <fancy/value.hpp>\nint twice(){return answer()*2;}\n',
            "release/examples/main.cpp":"#error do not compile vendor examples\n"})
        sha=lambda data:hashlib.sha256(data).hexdigest()
        sri=lambda data:"sha256-"+base64.b64encode(hashlib.sha256(data).digest()).decode()
        patch=b"--- a/include/fancy/value.hpp\n+++ b/include/fancy/value.hpp\n@@ -1,2 +1,2 @@\n #pragma once\n-inline int answer(){return 41;}\n+inline int answer(){return 42;}\n"
        url="https://example.invalid/api.zip"
        base="bcr/modules/fancy_api/"
        self.save(base+"metadata.json",json.dumps({"versions":["1.0.0","1.0.1"],"yanked_versions":{"1.0.1":"wrong type"}}))
        for ver in ["1.0.0","1.0.1"]:
            self.save(base+ver+"/source.json",json.dumps({
                "url":url,"strip_prefix":"release","integrity":sri(payload),"patch_strip":1,
                "patches":{"value.patch":sri(patch)}}))
            self.save(base+ver+"/MODULE.bazel",'module(name="fancy_api",version="'+ver+'")\nbazel_dep(name="rules_cc", version="0.1.2")\n')
            self.save(base+ver+"/patches/value.patch",patch.decode())
        self.save("xmake/packages/f/fancy/xmake.lua",
            'package("fancy")\nset_license("MIT")\nadd_urls("'+url+'")\nadd_versions("v1.0.0","'+sha(payload)+'")\n'
            'add_deps("cmake")\non_install(function(package)\n os.exec("this-command-must-never-run")\nend)\n')
        self.save("vcpkg/ports/fancy-lib/vcpkg.json",json.dumps({"name":"fancy-lib","version":"1.0.0","port-version":3,
            "dependencies":[{"name":"vcpkg-cmake","host":True}],"license":"MIT"}))
        self.save("vcpkg/versions/baseline.json",json.dumps({"default":{"fancy-lib":{"baseline":"1.0.0","port-version":3}}}))
        self.save("vcpkg/versions/f-/fancy-lib.json",json.dumps({"versions":[{"version":"1.0.0","port-version":3,"git-tree":"c"*40}]}))
        self.save("vcpkg/ports/fancy-lib/portfile.cmake",
            'vcpkg_from_github(REPO sample/fancy REF "v${VERSION}" SHA512 '+hashlib.sha512(payload).hexdigest()+')\n'
            'message(FATAL_ERROR "This must not run")\n')
        self.git_commit(reg, "vendor registry", init=True)
        for number,(scheme,package,version) in enumerate([
                ("vcpkg","fancy-lib","1.0.0#3"),("xmake","fancy","v1.0.0"),("bcr","fancy_api","1.0.0")]):
            with self.subTest(scheme=scheme):
                self.cwd=project/str(number)
                self.cwd.mkdir()
                self.save("cx.toml",'[package]\nname="client"\n'+
                    ('[native]\nkind="app"\nsources=["src/main.cpp"]\n' if number!=1 else '')+
                    '[adapters.lib]\nsources=["src/api.cpp"]\ndefines=["CX_ENABLED=1"]\n')
                self.save("src/main.cpp",'#include <cstdio>\n#include <fancy/value.hpp>\nint twice();\n'
                    'int main(){static_assert(CX_ENABLED == 1); std::printf("%d %d\\n",answer(),twice());}\n')
                self.data("registry", "manage","add","vendor",reg,"--path",scheme,"--offline")
                found=self.data("pkg", "search","fancy","--registry","vendor","--offline")["packages"][0]
                self.assertEqual(found["package"]["provider"],scheme)
                locator="vendor:"+package
                details=self.data("pkg", "info",locator,"--offline")["package"]
                self.assertEqual(details["format"],"cx-package/1")
                self.assertEqual(details["version"],version)
                self.assertEqual(details["dependencies"][0]["role"],"host" if number==0 else "build")
                opts=["--as","lib","--archive",reg/"api.zip","--offline"]
                if number==2:
                    self.assertTrue(self.data("pkg", "info",locator+"@1.0.1","--offline")["package"]["yanked"])
                    original=(self.cwd/"cx.toml").read_bytes()
                    self.cmd("add",locator+"@1.0.1",*opts,status=1)
                    self.assertEqual(original,(self.cwd/"cx.toml").read_bytes())
                added=self.data("add",locator,*opts)
                self.assertEqual(added["upstream"][locator]["source"]["sha256"],sha(payload))
                self.assertEqual(added["resolved"][locator],version)
                self.assertEqual(self.data("project", "plan","--locked","--offline")["status"],"planned")
                self.assertEqual(self.cmd("run","--locked","--offline").stdout,"42 84\n" if number==2 else "41 82\n")
                self.assertEqual(self.data("pkg", "why","lib","--locked","--offline")["edges"][0]["alias"],"lib")
                self.assertEqual(len(list((self.cwd/".cx/store").glob("*/src/include/fancy/value.hpp"))),1)
                tamper=next((self.cwd/".cx/store").glob("*/src/include/fancy/value.hpp"))
                tamper.write_text("#error changed inside cache\n")
                self.assertIn("integrity",self.cmd("run","--offline","--locked",status=1).stderr)

    def test_64_registry_integrity_and_transactionality(self):
        import base64
        project=self.cwd
        self.cmd("init", "client")
        self.cmd("lock")
        manifest=(project/"cx.toml").read_bytes()
        lock=(project/"cx.lock").read_bytes()
        self.cwd=reg=self.arena/"bcr"
        base="modules/safe/1.0.0/"
        self.save("modules/safe/metadata.json",'{"versions":["1.0.0"]}')
        self.save(base+"MODULE.bazel",'module(name="safe",version="1.0.0")\n')
        archive=reg/"sample.zip"
        digest=lambda data:"sha256-"+base64.b64encode(hashlib.sha256(data).digest()).decode()
        valid=self.archive_sample(archive,{"include/safe.h":"#define N 1\n"})
        good={"url":"https://example.invalid/sample.zip","integrity":digest(valid)}
        fail=("add","bcr:safe","--index-dir",reg,"--archive",archive,"--offline")
        def reject(doc,code):
            self.save(base+"source.json",json.dumps(doc))
            info=self.data(*fail,status=1,cwd=project)
            self.assertEqual(info["error"]["code"],code,info)
            self.assertEqual((project/"cx.toml").read_bytes(),manifest)
            self.assertEqual((project/"cx.lock").read_bytes(),lock)
        reject(dict(good,integrity=digest(b"wrong")),"integrity")
        unsafe=self.archive_sample(archive,{"../../outside":"do not create","include/safe.h":"\n"})
        reject(dict(good,integrity=digest(unsafe)),"archive")
        archive.write_bytes(valid)
        patch=b"--- ../outside\n+++ ../outside\n@@ -0,0 +1 @@\n+not allowed\n"
        self.save(base+"patches/change.patch",patch.decode())
        reject(dict(good,patches={"change.patch":digest(b"wrong")}),"integrity")
        reject(dict(good,patches={"change.patch":digest(patch)}),"patch")
        mismatch=b"--- include/safe.h\n+++ include/safe.h\n@@ -1 +1 @@\n-other content\n+override\n"
        self.save(base+"patches/change.patch",mismatch.decode())
        reject(dict(good,patches={"change.patch":digest(mismatch)}),"patch")
        self.assertFalse((self.arena/"outside").exists())
        self.save(base+"source.json",json.dumps(good))
        self.cwd=project
        preview=self.data(*fail,"--dry-run")
        self.assertEqual(preview["resolved"]["bcr:safe"],"1.0.0")
        self.assertEqual(manifest,(project/"cx.toml").read_bytes())
        self.assertFalse((project/".cx/store").exists())
        self.data(*fail)
        self.assertEqual(self.data("pkg", "tree","--locked","--offline")["edges"][0]["to"],"bcr:safe")

    def test_65_vcpkg_platform_features_and_git_tables(self):
        project=self.cwd
        self.cwd=reg=self.arena/"upstream"
        rev={"version":"1.2.3","port-version":0,"git-tree":"b"*40}
        port={"name":"port","version":"1.2.3","supports":"(linux | mingw) & (x64 | arm64)",
             "dependencies":[{"name":"win-only","platform":"windows & !mingw"}],
             "features":{"traits":{"description":"traits","dependencies":[{"name":"traits-tool","host":True}]},
                         "apple":{"description":"apple only","supports":"osx"}}}
        self.save("versions/baseline.json",json.dumps({"default":{"port":{"baseline":"1.2.3","port-version":0}}}))
        self.save("versions/p-/port.json",json.dumps({"versions":[rev]}))
        self.save("ports/port/vcpkg.json",json.dumps(port))
        data=self.archive_sample(reg/"archives/port/v1.2.3.tar.gz",{"library/include/port.hpp":"#define FEATURE 1\n"})
        self.save("ports/port/portfile.cmake",
                  'vcpkg_from_github(REPO sample/port REF "v1.2.3" SHA512 '+hashlib.sha512(data).hexdigest()+')\n')
        self.git_commit(reg, "port snapshot", init=True)
        self.cwd=project
        text='[package]\nname="consumer"\n[registries.vendor]\ngit="../upstream"\nref="main"\n'
        self.save("cx.toml",text+'[adapters.math]\nfeatures=["traits"]\n')
        self.save("src/main.cpp","#include <port.hpp>\nint main(){return FEATURE-1;}\n")
        self.data("registry", "manage","add","extra",reg,"--offline")
        self.data("registry", "manage","remove","extra")
        self.assertIn("[registries.vendor]",(project/"cx.toml").read_text())
        info=self.data("add","vendor:port","--as","math","--offline")
        item=info["upstream"]["vendor:port"]
        self.assertEqual(item["selectedFeatures"],["traits"])
        self.assertFalse(item["dependencies"][0]["active"])
        self.assertEqual(item["dependencies"][1]["role"],"host")
        self.cmd("run","--locked","--offline")
        self.cmd("remove","math")
        self.save("cx.toml",text+'[adapters.math]\nfeatures=["apple"]\n')
        failure=self.data("add","vendor:port","--as","math","--offline",status=1)
        self.assertEqual(failure["error"]["code"],"platform")
        self.assertNotIn("[dependencies]",(project/"cx.toml").read_text())
        self.data("registry", "manage","remove","vendor")
        self.assertNotIn("registries.vendor",(project/"cx.toml").read_text())

    def test_66_withdrawal_audit_preserves_lock(self):
        lib,_=self.git_library()
        team=self.arena/"team"
        self.cmd("registry", "manage","init",team)
        self.cmd("registry", "manage","link",lib,"--owner","acme","--index-dir",team,"--ref","v1.2.0")
        self.git_commit(team,"initial")
        self.cmd("registry", "manage","add","team",team,"--ref","main")
        self.cmd("add","team:libabc@1.2.0","--as","math")
        original=(self.cwd/"cx.lock").read_bytes()
        self.assertIn("team:libabc",self.cmd("pkg", "why","math","--locked","--offline").stdout)
        checks=self.data("registry", "manage","audit","--offline")
        self.assertEqual(checks["checks"][0]["status"],"active")
        self.cmd("registry", "index","yank","libabc@1.2.0","--index-dir",team,"--owner","acme","--reason","incomplete package")
        self.git_commit(team,"withdraw")
        changed=self.data("registry", "manage","audit","math",status=1)
        self.assertGreater(changed["alerts"],0)
        self.assertEqual(changed["checks"][0]["status"],"withdrawn")
        self.assertEqual(changed["checks"][0]["reason"],"incomplete package")
        self.assertEqual(original,(self.cwd/"cx.lock").read_bytes())
        self.assertEqual(self.cmd("run","--locked","--offline").stdout,"123\n")
        self.cmd("update","math",status=1)
        self.assertEqual(original,(self.cwd/"cx.lock").read_bytes())

    def test_67_publish_imports_as_verified_snapshots(self):
        import base64
        self.cwd=mirror=self.arena/"upstream"
        payload=self.archive_sample(mirror/"api.zip",{
            ".gitignore":"include/\n",".gitattributes":"include/* export-ignore\n",
            "include/value.hpp":"#pragma once\ninline int compute(){return 41;}\n",
            "src/value.cpp":'#include "value.hpp"\nint extra(){return compute()+1;}\n',
            "tests/extra.cpp":"#error not part of the adapter\n"})
        integrity="sha256-"+base64.b64encode(hashlib.sha256(payload).digest()).decode()
        self.save("modules/math/metadata.json",'{"versions":["1.0.0.bcr.1"]}')
        self.save("modules/math/1.0.0.bcr.1/source.json",json.dumps({"url":"https://example.invalid/fake.zip","integrity":integrity}))
        self.save("modules/math/1.0.0.bcr.1/MODULE.bazel",'module(name="math",version="1.0.0.bcr.1")\n')
        self.cwd=self.arena/"library"
        self.save("cx.toml",'[package]\nname="wrapper"\nversion="1.5.0"\nlicense="MIT"\nexports=["wrapper"]\n'
                  '[adapters.base]\nsources=["src/value.cpp"]\n')
        self.save("src/wrapper.cppm",'module;\n#include <value.hpp>\nint extra();\nexport module wrapper;\n'
                  'export int result(){return extra()+compute();}\n')
        data=self.data("add","bcr:math@1.0.0.bcr.1","--index-dir",mirror,"--archive",mirror/"api.zip",
                       "--offline","--as","base","--private")
        self.assertEqual(data["upstream"]["bcr:math"]["source"]["excludedGitFiles"],[".gitattributes",".gitignore"])
        code=self.save("consumer.cpp","int main(){return result()==83 ? 0:1;}\n")
        team=self.arena/"registry"
        self.cmd("registry", "manage","init",team)
        report=self.data("pkg", "publish","--consumer",code,"--run-consumer","--index-dir",team,"--owner","acme","--project","lib")
        self.assertEqual(report["packages"]["wrapper"]["downstream"]["execution"],"passed")
        self.assertEqual(self.data("registry", "manage","check",team,"--offline")["snapshots"],1)
        rev=self.git_commit(team,"publish")
        mirror.rename(self.arena/"unavailable")
        self.cwd=self.arena/"new client"
        self.save("cx.toml",'[package]\nname="app"\n')
        self.save("src/main.cpp","import wrapper;\n"+code.read_text())
        self.cmd("registry", "manage","add","team",team,"--ref",rev,"--offline")
        self.cmd("add","team:wrapper@1.5.0","--offline")
        tree=self.data("pkg", "tree","--locked","--offline")
        self.assertIn("vendor:math",tree["packages"])
        self.cmd("run","--offline","--locked")
        next(team.glob("sources/cx-vendor/sha256/*/src/include/value.hpp")).write_text("#error damaged\n")
        self.assertEqual(self.data("registry", "manage","check",team,"--offline",status=1)["error"]["code"],"integrity")
        self.cmd("run","--offline","--locked")


    def test_75_probe_catalog_without_compiler(self):
        # A client needs to discover probe names before installing a compiler.
        missing = {"CX_CXC": str(self.cwd/"missing-compiler")}
        catalog = self.data("toolchain", "capabilities", "--list", env=missing)
        self.assertTrue(catalog["listed"])
        names = [item["feature"] for item in catalog["probes"]]
        self.assertEqual(len(set(names)), len(names))
        refs = {item.get("reference"):item for item in catalog["probes"]}
        self.assertEqual(refs["P2841R7"]["feature"], "template-parameters")
        self.assertEqual(refs["P2688R7"]["mode"], "c++29")
        self.assertTrue(refs["P1103R3"]["modules"])
        self.assertNotIn("compiler", catalog)
        self.assertFalse((self.cwd/".cx").exists())
        for args in [("--list", "--probe", "std.expected"), ("--list","--cached"),("-j","0")]:
            self.assertIn("error", self.data("toolchain", "capabilities", *args, status=None, env=missing))

    def test_76_exact_probes_and_requirements(self):
        self.save("cx.toml",'[package]\nname = "probes"\ncpp = 26\n[requires]\nproposals = ["P2841R7"]\n')
        self.save("src/main.cpp","int main(){}\n")
        opts = ("capabilities", "--probe", "std.expected", "--probe", "P2841R7", "-j", "2")
        fresh = self.data(*opts)
        self.assertEqual(fresh["compiler"]["family"], "cxc")
        self.assertTrue(fresh["requiredSatisfied"])
        self.assertEqual(fresh["summary"], dict(total=2, required=2, passed=2, cached=0,
                                                unavailable=0, unsupported=0))
        self.assertEqual({p["feature"] for p in fresh["probes"]}, {"std.expected","template-parameters"})
        for p in fresh["probes"]:
            self.assertEqual([c["exitCode"] for c in p["checks"]], [0,0,0])
            self.assertEqual(p["tested"], "compile+link+run")
        repeated = self.data(*opts,"--cached")
        self.assertEqual(repeated["summary"]["cached"],2)
        self.assertEqual(self.data(*opts)["summary"]["cached"],0)
        unknown = self.data("toolchain", "capabilities","--probe","P2841R99", status=1)
        self.assertFalse(unknown["requiredSatisfied"])
        self.assertEqual(unknown["summary"]["required"],2)
        self.assertEqual(unknown["summary"]["unavailable"],1)
        self.assertEqual([p["feature"] for p in unknown["probes"] if p["status"]=="unavailable"],["P2841R99"])

    def test_77_probe_header_override(self):
        self.cmd("init","overlay")
        shadow = self.save("headers/expected","#include_next <expected>\n")
        # Compiler input names use the native path syntax, including spaces.
        env = {"CPLUS_INCLUDE_PATH":str(shadow.parent)}
        def check(status=0):
            return self.data("toolchain", "capabilities","--probe","std.expected","--cached",env=env,status=status)
        self.assertEqual(check()["summary"]["cached"],0)
        self.assertEqual(check()["summary"]["cached"],1)
        self.save("headers/expected","#error invalid-overlay\n")
        broken = check(status=1)
        self.assertEqual(broken["summary"]["unsupported"],1)
        self.assertIn("invalid-overlay",broken["probes"][0]["reason"])
        self.save("headers/expected","// restored\n#include_next <expected>\n")
        self.assertEqual(check()["summary"]["cached"],0)
        self.assertEqual(check()["summary"]["cached"],1)

    def test_78_cpp29_profile_and_private_module(self):
        self.cmd("new","edition","--cpp","29")
        self.cwd /= "edition"
        config=(self.cwd/"cx.toml").read_text()
        self.assertIn("29", config)
        self.save("cx.toml",config+'\n[requires]\nproposals = ["P2688R7", "P2841R7", "P1103R3"]\n')
        self.save("src/engine.cppm",
                  "export module engine;\nexport struct State;\nexport const State* open();\n"
                  "export int read(const State*);\nmodule :private;\nstruct State {int n;};\n"
                  "const State* open(){static const State s{42};return &s;}\n"
                  'int read(const State* s){if(s!=open())return -1;\n'
                  '  [[cx::unsafe("pointer_deref")]] {\n'
                  '    // SAFETY: s equals the address of the static object returned by open.\n'
                  '    return s->n;\n  }\n}\n')
        self.save("src/main.cpp",
                  "#include <concepts>\nimport engine;\n"
                  "template<class T> concept Complete = requires {sizeof(T);};\n"
                  "static_assert(!Complete<State>);\n"
                  "template<template<class> concept P, P T> int inspect(T n){\n"
                  "  return match (n) { case 42 => 0; case _ => 1; };\n}\n"
                  "int main(){return inspect<std::integral>(read(open()));}\n")
        self.cmd("check")
        self.cmd("run")
        probe = self.data("toolchain", "capabilities", "--probe", "P2841R7","--cached")
        self.assertEqual(probe["summary"]["required"],3)
        self.assertEqual(probe["summary"]["cached"],3)
        self.assertEqual(probe["compiler"]["family"],"cxc")
        self.save("src/main.cpp","import engine;\nint main(){return open()->n;}\n")
        self.cmd("build",status=1)

    def conan_fixture(self, remote=False, owner="_", channel="_"):
        import tarfile
        import io
        folder = self.arena/"registry"
        archive = folder/"abc.zip"
        data = self.archive_sample(archive, {
            "library-1.10/include/abc.hpp": "#pragma once\ninline int answer(){return 41;}\n"})
        sha = lambda payload: hashlib.sha256(payload).hexdigest()
        patch = b"--- a/include/abc.hpp\n+++ b/include/abc.hpp\n@@ -1,2 +1,2 @@\n #pragma once\n-inline int answer(){return 41;}\n+inline int answer(){return 42;}\n"
        recipe = (
            'from conan import ConanFile\n'
            'from pathlib import Path\n'
            'Path('+repr(str(self.arena/"executed"))+').touch()\n'
            'class ABC(ConanFile):\n'
            '    name = "libabc"\n'
            '    license = "MIT"\n'
            '    description = "a usable #library"\n'
            '    settings = ("os", "arch", "compiler")\n'
            '    options = {"shared": [True, False]}\n'
            '    package_type = "header-library"\n'
            '    def build_requirements(self):\n'
            '        self.tool_requires(\n'
            '            "ninja/1.12.0")\n'
            '        self.test_requires("catch2/3.4.0")\n'
        )
        yml = ('sources:\n  "1.10":\n    url:\n      - https://example.invalid/abc.zip\n'
               '      - https://mirror.invalid/abc.zip\n    sha256: "'+sha(data)+'"\n'
               'patches:\n  "1.10":\n    - patch_file: patches/increase.patch\n'
               '      sha256: "'+sha(patch)+'"\n      strip: 1\n')
        self.save("cx.toml",'[package]\nname="demo"\n')
        self.save("src/main.cpp", '#include <abc.hpp>\n#include <cstdio>\nint main(){std::printf("%d\\n",answer());}\n')
        if remote:
            def archive_export(path, name, data):
                with tarfile.open(path, "w:gz") as tgz:
                    part=tarfile.TarInfo(name)
                    part.size=len(data)
                    tgz.addfile(part, io.BytesIO(data))
            base = folder/"v2/conans"
            root = base/"libabc/1.10"/owner/channel
            rev = "a"*32
            files = root/"revisions"/rev/"files"
            files.mkdir(parents=True)
            self.save(base/"search.json", json.dumps({"results":[
                f"libabc/{v}@{owner}/{channel}" for v in ["1.9","1.10","1.10-rc1","1.8"]]+
                ["libabc/2.0@another/user", "untouched/0.0.1@unknown/channel"]}))
            self.save(root/"latest.json", json.dumps({"revision":rev,"time":"2025-01-01T00:00:00Z"}))
            self.save(files.with_suffix(".json"), json.dumps({"files":{
                "conan_export.tgz":{},"conan_sources.tgz":{},"conanfile.py":{}}}))
            self.save(files/"conanfile.py", recipe)
            archive_export(files/"conan_export.tgz","conandata.yml",yml.encode())
            archive_export(files/"conan_sources.tgz","patches/increase.patch",patch)
            return folder, files
        files = folder/"recipes/libabc/modern"
        self.save(files.parent/"config.yml",
            'versions:\n  "1.9": {folder: old}\n  1.10: {folder: modern}\n  "1.10-rc1": {folder: alpha}\n')
        self.save(files/"conanfile.py",recipe)
        self.save(files/"conandata.yml",yml)
        self.save(files/"patches/increase.patch",patch.decode())
        return folder, files

    def test_79_conan_git_registry(self):
        folder, files = self.conan_fixture()
        oid = self.git_commit(folder, "Conan index", init=True)
        meta = self.data("registry", "manage","add","vendor",folder,"--offline")
        self.assertEqual(meta["source"]["commit"], oid)
        self.assertEqual(meta["indexes"]["vendor"]["mode"], "archive")
        self.assertGreaterEqual(meta["indexes"]["vendor"]["documents"], 4)
        synced = self.data("registry", "manage","sync","vendor","--offline")
        self.assertEqual(synced["indexes"], meta["indexes"])
        rows = self.data("pkg", "search","libabc","--registry","vendor","--offline")["packages"]
        self.assertEqual(rows[0]["package"]["provider"],"conan")
        record = self.data("pkg", "info","vendor:libabc","--offline")["package"]
        self.assertEqual(record["version"],"1.10")
        self.assertEqual(record["license"],"MIT")
        self.assertEqual(record["description"],"a usable #library")
        self.assertEqual(record["optionNames"],["shared"])
        self.assertEqual(record["conan"]["folder"],"recipes/libabc/modern/")
        self.assertFalse(record["conan"]["recipeExecuted"])
        self.assertEqual([v["role"] for v in record["dependencies"]], ["build","dev"])
        self.assertEqual(len(record["source"]["urls"]),2)
        added = self.data("add","vendor:libabc","--archive",folder/"abc.zip","--offline")
        rec = added["upstream"]["vendor:libabc"]
        self.assertEqual(rec["source"]["patches"][0]["sha256"],
            hashlib.sha256((files/"patches/increase.patch").read_bytes()).hexdigest())
        self.assertEqual(rec["provenance"]["commit"], oid)
        self.assertEqual(self.cmd("run","--offline","--locked").stdout,"42\n")
        self.assertFalse((self.arena/"executed").exists())

    def test_80_conan_v2_revision(self):
        folder, files = self.conan_fixture(True)
        mirror = ["--index-dir",folder,"--offline"]
        rows = self.data("pkg", "search","lib","--registry","conan",*mirror)["packages"]
        self.assertEqual([p["name"] for p in rows],["libabc"])
        rec = self.data("pkg", "info","conan:libabc/1.10",*mirror)["package"]
        rev = "a"*32
        self.assertEqual(rec["revision"],rev)
        self.assertEqual(rec["conan"]["reference"],"libabc/1.10#"+rev)
        self.assertEqual(rec["source"]["patches"][0]["member"],"patches/increase.patch")
        self.assertEqual([p["version"] for p in rec["releases"]],["1.10","1.10-rc1","1.9","1.8"])
        latest=files.parents[2]/"latest.json"
        initial=latest.read_bytes()
        latest.unlink()
        self.data("pkg", "info","conan:libabc@1.10#abc",*mirror,status=1)
        added = self.data("add","conan:libabc@1.10#"+rev,*mirror,"--archive",folder/"abc.zip")
        upstream = added["upstream"]["conan:libabc"]
        self.assertEqual(upstream["conan"]["revision"],rev)
        self.assertEqual(upstream["provider"],"conan")
        self.assertEqual(len(upstream["source"]["patches"][0]["sha256"]),64)
        self.assertEqual(upstream["source"]["recipeSha256"],rec["source"]["recipeSha256"])
        latest.write_bytes(initial)
        self.assertEqual(self.data("registry", "manage","audit",*mirror)["alerts"],0)
        rev2="b"*32
        shutil.copytree(files.parent,files.parents[1]/rev2)
        latest.write_text(json.dumps({"revision":rev2}))
        alert=self.data("registry", "manage","audit",*mirror,status=1)
        self.assertEqual(alert["checks"][0]["currentRevision"],rev2)
        self.assertEqual(alert["checks"][0]["lockedRevision"],rev)
        shutil.rmtree(folder)
        self.assertEqual(self.cmd("run","--offline","--locked").stdout,"42\n")
        self.assertFalse((self.arena/"executed").exists())

    def test_81_conan_scoped_registry(self):
        folder, files = self.conan_fixture(True,"myorg","stable")
        reg = ('[registries.acme]\nformat="conan-v2"\nurl="https://example.invalid/api/conan/"\n'
               'user="myorg"\nchannel="stable"\n')
        self.save("cx.toml",'[package]\nname="test"\n'+reg)
        opts=["--index-dir",folder,"--offline"]
        rec=self.data("pkg", "info","acme:libabc",*opts)["package"]
        self.assertEqual(rec["provenance"]["url"],"https://example.invalid/api/conan")
        self.assertEqual(rec["conan"]["reference"],"libabc/1.10@myorg/stable#"+"a"*32)
        self.data("pkg", "info","conan:libabc",*opts,status=1)
        self.data("add","acme:libabc/1.10",*opts,"--archive",folder/"abc.zip")
        self.assertEqual(self.cmd("run","--offline","--locked").stdout,"42\n")
        self.assertFalse((self.arena/"executed").exists())
        self.data("registry", "manage","add","bad","https://user:secret@example.invalid","--format","conan-v2",status=1)
        self.assertNotIn("secret",(self.cwd/"cx.toml").read_text())

    def test_82_conan_untrusted_recipes(self):
        folder, files = self.conan_fixture()
        opts=["--offline","--index-dir",folder]
        self.cmd("lock","--offline")
        before=[(self.cwd/f).read_bytes() for f in ["cx.toml","cx.lock"]]
        recipe=(files/"conanfile.py").read_text()
        data=(files/"conandata.yml").read_text()
        def fail(code):
            result=self.data("add","conan:libabc@1.10",*opts,"--archive",folder/"abc.zip",status=1)
            self.assertEqual(result["error"]["code"],code,result)
            self.assertEqual(before,[(self.cwd/f).read_bytes() for f in ["cx.toml","cx.lock"]])
            self.assertFalse((self.arena/"executed").exists())
        self.save(files/"conandata.yml",data+"\nsources: {}\n")
        fail("conan")
        self.save(files/"conandata.yml",data.replace("patches/increase.patch","../outside"))
        fail("patch")
        self.save(files/"conandata.yml",data.replace("sha256: \"","sha256: \"0"))
        fail("integrity")
        self.save(files/"conandata.yml",data)
        self.save(files/"conanfile.py",recipe.replace('"libabc"','"different"'))
        fail("integrity")
        for edge in ['self.requires(f"fmt/{self.version}")','self.requires("fmt/11.1.4@other/stable")',
                     'if self.options.shared:\n            self.requires("fmt/11.1.4")']:
            self.save(files/"conanfile.py",recipe+"    def requirements(self):\n        "+edge+"\n")
            fail("adapter")
        self.save(files/"conanfile.py",recipe+'    def requirements(self):\n        self.requires("fmt/11.1.4")\n')
        rec=self.data("pkg", "info","conan:libabc@1.10",*opts)["package"]
        self.assertEqual(rec["dependencies"][-1]["role"],"target")
        self.assertEqual(rec["dependencies"][-1]["version"],"11.1.4")
        self.assertFalse((self.arena/"executed").exists())


    def test_83_conan_mapped_dependencies(self):
        reg, lib = self.conan_fixture()
        args=["--index-dir",reg,"--offline"]
        recipe=(lib/"conanfile.py").read_text().replace('{"shared": [True, False]}',
            '{"shared": [True, False], "use_std_fmt": [True, False]}\n'
            '    default_options = {"shared": False, "use_std_fmt": False}')
        self.save(lib/"conanfile.py",recipe+(
            '    def requirements(self):\n'
            '        if not self.options.get_safe("use_std_fmt"):\n'
            '            fmt_version = self.conan_data["fmt_version_mapping"][self.version]\n'
            '            self.requires(f"fmt/{fmt_version}", transitive_headers=True)\n'
            '        else:\n'
            '            self.requires("other/3.2")\n'))
        self.save(lib/"conandata.yml",'fmt_version_mapping:\n  1.10: "[>=10 <12]"\n'+(lib/"conandata.yml").read_text())
        (reg/"archives").mkdir()
        shutil.copyfile(reg/"abc.zip",reg/"archives/abc.zip")
        fmt = reg/"recipes/fmt/all"
        self.save(fmt.parent/"config.yml",'versions:\n  11.1.4: {folder: all}\n  11.1.5-rc1: {folder: dev}\n  12.0: {folder: next}\n')
        self.save(fmt/"conanfile.py",'class Fmt(ConanFile):\n    name = "fmt"\n')
        payload=self.archive_sample(reg/"archives/fmt.zip",{"fmt/include/fmt/sample.h":"#define EXPECTED 42\n"})
        self.save(fmt/"conandata.yml", 'sources:\n  11.1.4:\n    url: https://example.invalid/fmt.zip\n'
            '    sha256: "'+hashlib.sha256(payload).hexdigest()+'"\n')
        self.save("src/main.cpp", '#include <abc.hpp>\n#include <fmt/sample.h>\nint main(){return answer()!=EXPECTED;}\n')
        record=self.data("pkg", "info","conan:libabc",*args)["package"]
        self.assertEqual(record["selectedOptions"]["use_std_fmt"], False)
        fmt_dep,other_dep=record["dependencies"][-2:]
        self.assertEqual(fmt_dep["versionSources"],{"fmt_version":"fmt_version_mapping[1.10]"})
        self.assertTrue(fmt_dep["active"])
        self.assertFalse(other_dep["active"])
        config=(self.cwd/"cx.toml").read_text()
        self.save("cx.toml",config+'[adapters.abc.options]\nno_such_option=true\n')
        error=self.data("add","conan:libabc","--as","abc",*args,status=1)
        self.assertEqual(error["error"]["code"],"adapter")
        self.save("cx.toml",config+'[adapters.abc.options]\nuse_std_fmt=true\n')
        error=self.data("add","conan:libabc","--as","abc",*args,status=1)
        self.assertIn("other",error["error"]["message"])
        self.save("cx.toml",config+'[adapters.abc.options]\nuse_std_fmt=false\n')
        added=self.data("add","conan:libabc","--as","abc",*args)
        self.assertEqual(added["resolved"]["conan:fmt"],"11.1.4")
        self.assertNotIn("conan:other",added["resolved"])
        self.cmd("run","--locked","--offline")
        self.assertFalse((self.arena/"executed").exists())

    def test_84_conan_version_ranges(self):
        reg,lib=self.conan_fixture()
        args=["--index-dir",reg,"--offline"]
        versions=["0.1.9","0.1.10","0.2.0","1.2.3","1.2.3.4","1.2.4","1.10",
                  "2.0.0-beta.1","2.1.0-rc.1","2.2.0","3.0"]
        self.save(lib.parent/"config.yml","versions:\n"+"".join(
            '  "'+v+'": {folder: modern}\n' for v in versions))
        for expr,value in [(">=1.0 <2","1.10"),("~1.2.3","1.2.4"),("^0.1.2","0.1.10"),
                (">=0.1 <0.2 || ^2","2.2.0"),("1.2.3.*","1.2.3.4"),("*","3.0"),
                (">=1 <2.2, include_prerelease","2.1.0-rc.1"),(">=1 <2.2","1.10"),
                (">=1 <2, include_prerelease","1.10")]:
            with self.subTest(expr=expr):
                rec=self.data("pkg", "info","conan:libabc@["+expr+"]",*args)["package"]
                self.assertEqual(rec["version"],value)
        for expr in ("[3 <1]","[>>>1]","[>1 || ]","[~a]","[*, unknown]"):
            self.data("pkg", "info","conan:libabc@"+expr,*args,status=1)
        added=self.data("add","conan:libabc@[>=1 <2]",*args,"--archive",reg/"abc.zip")
        self.assertEqual(added["resolved"]["conan:libabc"],"1.10")
        self.assertIn("conan:libabc@[>=1 <2]",(self.cwd/"cx.toml").read_text())
        self.assertEqual(self.cmd("run","--locked","--offline").stdout,"42\n")

    def test_85_cpp_draft_probes(self):
        self.save("cx.toml",'[package]\nname = "draft"\ncpp = 29\n')
        self.save("src/main.cpp","int main(){}\n")
        editions = {
            23: ["P3658R1", "P1949R6", "P2071R2", "P2290R3", "P3899R3", "P3950R1", "P3847R1", "P3733R1"],
            26: ["P4466R2", "P4101R1", "P3861R1", "P4451R2", "P4453R1"],
            29: ["P4354R0", "P2414R12", "P2434R5", "P3347R6", "P3822R2", "P2953R5", "P3424R2", "P3248R5", "P4206R0", "P3154R3"],
        }
        rejected = {"P3658R1", "P1949R6", "P2071R2", "P2290R3", "P3899R3", "P4466R2", "P4101R1", "P2953R5", "P3424R2", "P4206R0", "P3154R3"}
        catalog = {t.get("reference"):t for t in self.data("toolchain", "capabilities", "--list")["probes"]}
        args = ["capabilities", "-j", "2"]
        for mode, proposals in editions.items():
            for paper in proposals:
                row = catalog[paper]
                self.assertEqual(row["mode"], "c++" + str(mode))
                self.assertEqual(row["requiresRejection"], paper in rejected)
                args.extend(["--probe", paper])
        actual = self.data(*args)
        self.assertEqual(actual["summary"]["passed"], sum(map(len, editions.values())))
        for row in actual["probes"]:
            self.assertTrue(row["required"])
            checks = row["checks"]
            self.assertEqual([c["exitCode"] for c in checks[:3]], [0, 0, 0])
            if row["reference"] in rejected:
                self.assertEqual(row["tested"], "compile+link+run+reject")
                self.assertEqual(checks[-1]["exitCode"], 1)
                self.assertTrue(checks[-1]["matched"])
                self.assertEqual(checks[-1]["expected"], "reject")
                self.assertTrue(checks[-1]["diagnostics"])
            else:
                self.assertEqual(len(checks), 3)
        self.assertEqual(self.data(*args, "--cached")["summary"]["cached"], sum(map(len, editions.values())))

    def test_86_cpp_draft_wrong_rejection(self):
        self.save("cx.toml", '[package]\nname = "wrongreason"\ncpp = 29\n')
        self.save("src/main.cpp", "int main(){}\n")
        path = self.cwd / "shadow/ostream"
        def exercise(replacement, status):
            # Only the negative example includes <ostream> directly.
            self.save("shadow/ostream", "#if __INCLUDE_LEVEL__ == 1\n" + replacement +
                      "\n#else\n#include_next <ostream>\n#endif\n")
            return self.data("toolchain", "capabilities", "--probe", "P3154R3", "--cached",
                             env={"CPLUS_INCLUDE_PATH":str(path.parent)}, status=status)["probes"][0]
        self.assertTrue(exercise("#include_next <ostream>", 0)["checks"][-1]["matched"])
        self.assertTrue(exercise("#include_next <ostream>", 0)["cached"])
        for header, code in (("namespace std{struct ostream{void operator<<(signed char);};}", 0),
                             ('#error "deprecated signed char"', 1)):
            row = exercise(header, 1)
            self.assertFalse(row["cached"])
            self.assertEqual(row["status"], "unsupported")
            self.assertEqual(row["checks"][-1]["exitCode"], code)
            self.assertFalse(row["checks"][-1]["matched"])
        self.assertTrue(exercise("#include_next <ostream>", 0)["checks"][-1]["matched"])

    def test_87_proposal_inferred_switches(self):
        base = '[package]\nname = "switches"\n[requires]\nproposals = ["P4466R2","P4451R2"]\n'
        self.save("cx.toml", base)
        self.save("src/main.cpp",
                  "#include <contracts>\nnamespace one{inline namespace two{constexpr int n=42;}"
                  "using two::n;}\nstatic_assert(^^one::n == ^^one::two::n);\n"
                  "int read(int i) pre<std::contracts::controls::enforced>(i>0){return i;}\n"
                  "int main(){return read(one::n) != 42;}\n")
        self.cmd("run")
        for key in ("contracts", "reflection"):
            self.save("cx.toml", base + key + " = false\n")
            self.assertIn("requires."+key, self.cmd("project", "plan", status=1).stderr)
        self.save("cx.toml", base.replace("[requires]", "cpp = 26\n[requires]")
                  .replace("P4466R2", "P3424R2"))
        self.assertIn("C++29", self.cmd("project", "plan", status=1).stderr)

    def cmake_registry(self, items):
        root = self.arena / "catalog"
        for name, (files, deps) in items.items():
            recipe = root / "recipes" / name / "all"
            self.save(recipe.parent / "config.yml", "versions:\n  1.0.0: {folder: all}\n")
            self.save(recipe / "conanfile.py", 'class Entry(ConanFile):\n    name = "' + name +
                      '"\n    def requirements(self):\n' +
                      ''.join('        self.requires("' + d + '/1.0.0")\n' for d in deps) +
                      '        pass\n    def build(self):\n        raise RuntimeError("not a build driver")\n')
            payload = self.archive_sample(root / ("archives/" + name + ".zip"),
                                          {"pkg/" + k: v for k, v in files.items()})
            self.save(recipe / "conandata.yml",
                      "sources:\n  1.0.0:\n    url: https://example.invalid/" + name +
                      '.zip\n    sha256: "' + hashlib.sha256(payload).hexdigest() + '"\n')
        self.git_commit(root, "upstream catalog", init=True)
        return root

    def test_88_registry_cmake_subproject(self):
        catalog = self.cmake_registry({
            "numbers": ({
                "CMakeLists.txt": """cmake_minimum_required(VERSION 3.18)
if(NOT DEFINED PROJECT_NAME)
  message(FATAL_ERROR "missing consumer")
endif()
project(numbers LANGUAGES CXX)
if(PROJECT_IS_TOP_LEVEL OR CMAKE_SOURCE_DIR STREQUAL PROJECT_SOURCE_DIR)
  message(FATAL_ERROR "built as top level")
endif()
option(NUMBERS_INSTALL "install" ON)
if(NUMBERS_INSTALL OR BUILD_TESTING)
  execute_process(COMMAND never-run)
endif()
find_package(inner CONFIG REQUIRED)
find_package(Threads REQUIRED)
add_library(numbers STATIC code.cpp)
add_library(numbers::numbers ALIAS numbers)
target_link_libraries(numbers PRIVATE inner::inner PUBLIC Threads::Threads)
target_compile_definitions(numbers PRIVATE INSIDE=1 PUBLIC FACTOR=2 INTERFACE PUBLIC_ONLY=4)
target_include_directories(numbers PRIVATE impl PUBLIC $<BUILD_INTERFACE:api>)
add_executable(example example.cpp)
""",
                "api/numbers.hpp": "#pragma once\nint value();\n",
                "impl/only.hpp": "#pragma once\ninline int increment(){return 1;}\n",
                "example.cpp": "#error examples must not be compiled\n",
                "code.cpp": """#include <numbers.hpp>
#include <only.hpp>
#include <inner.hpp>
#if !INSIDE || defined(PUBLIC_ONLY) || !INNER_MACRO
#error incorrect implementation usage
#endif
int value(){return FACTOR*(inner()+increment());}
"""}, ["inner"]),
            "inner": ({
                "CMakeLists.txt": """project(inner LANGUAGES CXX)
add_library(inner INTERFACE)
target_include_directories(inner INTERFACE include)
target_compile_definitions(inner INTERFACE INNER_MACRO=1)
""",
                "include/inner.hpp": "inline int inner(){return 20;}\n"}, [])})
        root = self.cwd
        for native in [False, True]:
            self.cwd = root / ("native" if native else "modules")
            self.cwd.mkdir()
            self.save("cx.toml", '[package]\nname="client"\n' +
                      ('[native]\nkind="app"\nsources=["src/main.cpp"]\n' if native else ''))
            self.save("src/main.cpp", """#include <numbers.hpp>
#if defined(INSIDE) || defined(INNER_MACRO) || __has_include(<only.hpp>) || __has_include(<inner.hpp>)
#error private requirement leaked
#endif
static_assert(FACTOR == 2 && PUBLIC_ONLY == 4);
int main(){return value() != 42;}
""")
            self.data("registry", "manage", "add", "vendor", catalog, "--offline")
            add = self.data("add", "vendor:numbers", "--as", "math", "--offline")
            build = add["upstream"]["vendor:numbers"]["build"]
            self.assertEqual(build["format"], "cx-upstream-build/1")
            self.assertEqual(build["frontend"], "cmake")
            self.assertEqual(build["target"], "numbers")
            self.assertEqual(build["options"]["Release"]["NUMBERS_INSTALL"], "OFF")
            self.assertEqual(build["interface"]["privateDependencies"], ["inner"])
            self.assertEqual(build["interface"]["includes"], ["api"])
            self.assertEqual(build["interface"]["sources"], ["code.cpp"])
            self.assertIn("impl", build["interface"]["compile"]["includes"])
            self.assertTrue(build["interface"]["linkThreads"])
            self.assertNotIn(str(self.arena), json.dumps(build, ensure_ascii=False))
            self.assertEqual(add["upstream"]["vendor:inner"]["build"]["kind"], "interface")
            before = (self.cwd / "cx.lock").read_bytes()
            self.cmd("run", "--offline", "--locked")
            self.cmd("run", "--offline", "--locked", "--release")
            shutil.move(self.cwd / ".cx/store", self.cwd / "old-store")
            self.data("pkg", "fetch", "--locked", "--offline")
            self.cmd("run", "--offline", "--locked")
            self.assertEqual((self.cwd / "cx.lock").read_bytes(), before)

    def test_89_registry_explicit_cmake_alias_and_options(self):
        files = {"include/value.hpp": "int answer();\n",
                 "src/good.cpp": "#include <value.hpp>\nint answer(){return 42;}\n",
                 "src/bad.cpp": "#error disabled feature\n",
                 "CMakeLists.txt": """project(api CXX)
option(FAST "fast library" OFF)
add_library(values STATIC)
add_library(api::values ALIAS values)
if(FAST)
  target_sources(values PRIVATE src/good.cpp)
else()
  target_sources(values PRIVATE src/bad.cpp)
endif()
target_include_directories(values PUBLIC include)
"""}
        self.cmake_registry({"api": (files, [])})
        self.save("cx.toml", """[package]
name="consumer"
[registries.vendor]
git="../catalog"
[adapters.lib.cmake]
target="api::values"
[adapters.lib.cmake.options]
FAST=true
""")
        self.save("src/main.cpp", "#include <value.hpp>\nint main(){return answer()!=42;}\n")
        added = self.data("add", "vendor:api", "--as", "lib", "--offline")
        model = added["upstream"]["vendor:api"]["build"]
        self.assertEqual(model["target"], "values")
        self.assertEqual(model["interface"]["sources"], ["src/good.cpp"])
        self.cmd("run", "--locked", "--offline")
        self.save("cx.toml", (self.cwd / "cx.toml").read_text().replace("FAST=true", "FAST=false"))
        self.cmd("run", "--locked", "--offline", status=1)

    def test_90_registry_cmake_refusals(self):
        marker = self.arena / "should-not-exist"
        bad = {
            "custom": ('execute_process(COMMAND cmake -E touch "' + marker.as_posix() + '")',
                       "migration-command"),
            "matrix": ('target_compile_definitions(NAME PUBLIC "$<$<CONFIG:Debug>:ALT=1>")',
                       "migration-matrix"),
            "path": ('target_include_directories(NAME PUBLIC "../escape")', "migration-path"),
            "option": ('target_compile_options(NAME PUBLIC -fno-rtti)', "migration-option"),
            "cycle": ('target_link_libraries(NAME PUBLIC NAME)', "migration-cycle"),
        }
        self.cmake_registry({
            name: ({"include/demo.hpp": "#pragma once\n", "source.cpp": "#error not selected\n",
                    "CMakeLists.txt": ("""project(NAME LANGUAGES CXX)
add_library(NAME STATIC source.cpp)
target_include_directories(NAME PUBLIC include)
""" + rule + "\n").replace("NAME", name)}, [])
            for name, (rule, _) in bad.items()})
        base = '[package]\nname="client"\n[registries.vendor]\ngit="../catalog"\n'
        self.save("src/main.cpp", "int main(){}\n")
        for key, (_, code) in bad.items():
            with self.subTest(key=key):
                config = base + '[adapters.lib.cmake]\ntarget="' + key + '"\n'
                self.save("cx.toml", config)
                result = self.data("add", "vendor:" + key, "--as", "lib", "--offline", status=1)
                self.assertEqual(result["error"]["code"], code, result)
                self.assertEqual((self.cwd / "cx.toml").read_text(), config)
                self.assertFalse((self.cwd / "cx.lock").exists())
                self.assertFalse(marker.exists())
        self.save("cx.toml", base)
        self.data("add", "vendor:path", "--offline", status=1)
        auto = self.data("add", "vendor:custom", "--offline")["upstream"]["vendor:custom"]
        self.assertEqual(auto["build"]["frontend"], "headers")
        self.assertEqual(auto["build"]["skippedCMake"]["code"], "migration-command")
        self.assertEqual(auto["build"]["interface"]["sources"], [])
        self.assertFalse(marker.exists())
        self.cmd("run", "--locked", "--offline")

    def test_91_portfile_patch_urls_and_xmake_set_urls(self):
        reg = self.arena / "upstream"
        xrepo, ports = reg / "xrepo", reg / "ports"
        url = "https://example.invalid/fancy-$(version).zip"
        self.save(xrepo / "packages/f/fancy/xmake.lua",
                  'package("fancy")\nadd_urls("https://example.invalid/obsolete")\n'
                  'set_urls("' + url + '", "https://example.invalid/fancy.git")\n'
                  'add_versions("1.2.3","' + "f"*64 + '")\n')
        info = self.data("pkg", "info", "xmake:fancy", "--index-dir", xrepo, "--offline")["package"]
        self.assertEqual(info["source"]["urls"], ["https://example.invalid/fancy-1.2.3.zip"])
        self.save(ports / "versions/baseline.json", json.dumps(
            {"default":{"fancy":{"baseline":"1.2.3","port-version":0}}}))
        self.save(ports / "ports/fancy/vcpkg.json", '{"name":"fancy","version":"1.2.3"}')
        self.save(ports / "versions/f-/fancy.json", json.dumps(
            {"versions":[{"version":"1.2.3","port-version":0,"git-tree":"a"*40}]}))
        patch_url = "https://example.invalid/fix.patch?full_index=1&x=t,u"
        self.save(ports / "ports/fancy/portfile.cmake",
                  "#[=[ vcpkg_from_github(REPO wrong/wrong) ]=]\n"
                  "vcpkg_download_distfile(PATCH URLS " + patch_url +
                  " FILENAME fix.patch SHA512 " + "d"*128 + ")\n"
                  'VCPKG_FROM_GITHUB(REPO acme/fancy REF "v${VERSION}" SHA512 '
                  + "a"*128 + ' PATCHES "${PATCH}")\n')
        info = self.data("pkg", "info", "vcpkg:fancy", "--index-dir", ports, "--offline")["package"]
        self.assertEqual(info["source"]["patches"],
                         [{"url":patch_url, "integrity":"sha512:"+"d"*128, "strip":1}])


    def test_92_generated_registry_c_library(self):
        package = "base-1.0.0/"
        inputs = {
            "BUILD.bazel": "# overlay at archive root\n",
            package + "header.in": "#pragma once\n#cmakedefine01 FOUND_HEADER\n",
            package + "blob.bin": b"\0\xde\xad\xbe\xef\xff\0",
            package + "part.txt": "xyz#define MAGIC 41\n#error not in range\n",
            package + "CMakeLists.txt": r"""cmake_minimum_required(VERSION 3.20)
project(base VERSION 1.0.0 LANGUAGES C)
option(BASE_BUILD_SHARED "shared build" ON)
option(BASE_BUILD_TESTING "test programs" ON)
get_property(multi GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(multi OR BASE_BUILD_SHARED OR BASE_BUILD_TESTING)
  message(FATAL_ERROR "wrong build context")
endif()
include(CheckIncludeFile)
include(CheckTypeSize)
include(CheckCSourceCompiles)
check_include_file(stdarg.h FOUND_HEADER)
check_type_size(an_extension EXTRA)
check_c_source_compiles("int main() {return 1;}" OPTIONAL_TEST)
if(HAVE_EXTRA OR OPTIONAL_TEST)
  message(FATAL_ERROR "invented capabilities")
endif()
file(READ header.in begin)
file(READ blob.bin blob OFFSET 1 LIMIT 4 HEX)
file(READ part.txt line OFFSET 3 LIMIT 16)
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/options.cmakein "${begin}")
file(APPEND ${CMAKE_CURRENT_BINARY_DIR}/options.cmakein "${line}")
file(APPEND ${CMAKE_CURRENT_BINARY_DIR}/options.cmakein "#define DIGEST 0x@blob@u\n")
configure_file(${CMAKE_CURRENT_BINARY_DIR}/options.cmakein options.h @ONLY)
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/extra.c "int extra(void) {return 1;}\n")
add_library(base_static STATIC main.c ${CMAKE_CURRENT_BINARY_DIR}/extra.c)
set_target_properties(base_static PROPERTIES C_STANDARD 17 C_EXTENSIONS OFF ARCHIVE_OUTPUT_NAME base)
target_include_directories(base_static PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}>)
target_compile_definitions(base_static PRIVATE INTERNAL=1)
""",
            package + "main.c": """#include <options.h>
#if defined(__cplusplus) || !defined(INTERNAL) || __STDC_VERSION__ != 201710L
#error C17 compilation required
#endif
int extra(void);
int answer(void) { return MAGIC + extra(); }
"""}
        catalog = self.cmake_registry({"base": (inputs, [])})
        client = """#include <options.h>
#if defined(INTERNAL) || !FOUND_HEADER || DIGEST != 0xdeadbeefu
#error wrong C interface
#endif
extern "C" int answer(void);
int main() { return answer() != 42; }
"""
        root = self.cwd
        for mode in ["modules", "native"]:
            self.cwd = root / mode
            self.cwd.mkdir()
            self.save("cx.toml", '[package]\nname="example"\n' + (
                '[native]\nkind="app"\nsources=["src/main.cpp"]\n' if mode=="native" else ''))
            self.save("src/main.cpp", client)
            self.data("registry", "manage", "add", "up", catalog, "--offline")
            info = self.data("add", "up:base", "--offline", "--as", "lib")
            model = info["upstream"]["up:base"]["build"]
            self.assertEqual(model["directory"], "base-1.0.0")
            self.assertEqual(model["target"], "base_static")
            api = model["interface"]
            self.assertEqual(api["cStandard"], 17)
            self.assertFalse(api["gnuC"])
            self.assertEqual(api["includes"], [package+"cx-generated"])
            self.assertEqual(set(api["sources"]), {package+"main.c",package+"cx-generated/extra.c"})
            self.assertEqual(model["options"]["Debug"]["HAVE_EXTRA"], "OFF")
            self.assertEqual(model["options"]["Release"]["FOUND_HEADER"], "ON")
            expected = b"#pragma once\n#define FOUND_HEADER 1\n#define MAGIC 41\n#define DIGEST 0xdeadbeefu\n"
            self.assertEqual(model["generated"]["cx-generated/options.h"],
                             hashlib.sha256(expected).hexdigest())
            self.assertEqual(set(model["generated"]), {"cx-generated/options.h", "cx-generated/extra.c"})
            self.assertNotIn(str(self.arena), json.dumps(model, ensure_ascii=False))
            lock = (self.cwd / "cx.lock").read_bytes()
            compiler = next(iter(json.loads(lock)["requests"].values()))["compiler"]
            if "frontendSha256" in compiler:
                self.assertRegex(compiler["cFrontendSha256"], "^[a-f0-9]{64}$")
            self.data("check", "--locked", "--offline")
            self.cmd("run", "--locked", "--offline")
            self.cmd("run", "--locked", "--offline", "--release")
            self.assertEqual(self.data("build", "--locked", "--release", "--offline")["compiled"], 0)
            commands = json.loads((self.cwd / ".cx/compile_commands.json").read_text())
            units = [item["arguments"] for item in commands if item["file"].endswith(".c")]
            self.assertEqual(len(units), 2)
            for args in units:
                self.assertIn("-std=c17", args)
                self.assertEqual(args[args.index("-x")+1], "c")
                self.assertNotIn("-fmodules", args)
            shutil.move(self.cwd / ".cx/store", self.cwd / "before")
            self.data("pkg", "fetch", "--offline", "--locked")
            self.assertEqual(lock, (self.cwd / "cx.lock").read_bytes())
            actual, = (self.cwd/".cx/store").glob("*/src/base-*/cx-generated/options.h")
            self.assertEqual(actual.read_bytes(), expected)
            self.assertFalse(actual.with_name("options.cmakein").exists())
            self.cmd("run", "--offline", "--locked")
            actual.write_bytes(b"#define MAGIC 12\n")
            self.data("build", "--offline", "--locked", status=1)

    def test_93_registry_generated_files_are_bounded(self):
        rejected = {
            "conflict": ('file(WRITE "${PROJECT_BINARY_DIR}/config.hpp" "${CMAKE_BUILD_TYPE}")',
                         "migration-matrix"),
            "existing": ('file(APPEND "${PROJECT_BINARY_DIR}/reserved.hpp" "overwritten")',
                         "migration-path"),
            "escape": ('file(APPEND "${PROJECT_BINARY_DIR}/../injected.h" "no")',
                       "migration-path"),
            "leak": ('file(WRITE "${PROJECT_BINARY_DIR}/bad.h" "${CMAKE_CURRENT_SOURCE_DIR}")',
                     "migration-path"),
            "binary": ("file(READ blob.bin payload)", "migration-syntax"),
        }
        cases = {}
        for name, (op, _) in rejected.items():
            files = {"include/ok.hpp":"#pragma once\n", "blob.bin": b"a\0b",
                     "CMakeLists.txt": ("project(NAME LANGUAGES CXX)\n" + op +
                     "\nadd_library(NAME INTERFACE)\ntarget_include_directories(NAME INTERFACE include)\n"
                     ).replace("NAME", name)}
            if name == "existing":
                files["cx-generated/reserved.hpp"] = "unchanged"
            cases[name] = (files, [])
        self.cmake_registry(cases)
        self.save("src/main.cpp", "int main(){}\n")
        for name, (_, code) in rejected.items():
            with self.subTest(name=name):
                toml = ('[package]\nname="consumer"\n[registries.vendor]\ngit="../catalog"\n'
                        '[adapters.lib.cmake]\ntarget="'+name+'"\n')
                self.save("cx.toml", toml)
                result = self.data("add", "vendor:"+name, "--as", "lib", "--offline", status=1)
                self.assertEqual(result["error"]["code"], code, result)
                self.assertEqual((self.cwd/"cx.toml").read_text(), toml)
                self.assertFalse((self.cwd/"cx.lock").exists())
                self.assertFalse((self.cwd/"injected.h").exists())


if __name__ == "__main__":
    unittest.main(verbosity=2)
