#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Review the same header API on the native host and a real WASI target pack."""

import argparse
import hashlib
import io
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import zipfile


PRIVATE = "private-cx-review-capability-fixture"
TARGET = "wasm32-wasi"


def check(ok, detail):
    if not ok:
        raise RuntimeError(str(detail)[:2400])


def put(file, contents):
    file.parent.mkdir(parents=True, exist_ok=True)
    file.write_bytes(contents if isinstance(contents, bytes) else contents.encode())


def digest(file):
    return hashlib.sha256(file.read_bytes()).hexdigest()


def protected(project):
    paths = [*project.glob("cx.*"), *project.glob("tests/*"), *project.glob("src/*"),
             *(project / ".cx/store").rglob("*")]
    return {p.relative_to(project).as_posix(): digest(p) for p in paths if p.is_file()}


class Trial:
    def __init__(self, args, root):
        self.args, self.root = args, root
        self.commands, self.reports, self.checks = [], [], []
        self.env = {k: v for k, v in os.environ.items()
                    if k.upper() in ("COMSPEC", "SYSTEMROOT", "WINDIR", "PATHEXT", "LANG", "LC_ALL")}
        self.env.update(PATH="", HOME=str(root), USERPROFILE=str(root), TMPDIR=str(root),
                        TEMP=str(root), TMP=str(root), NO_COLOR="1",
                        CX_TARGET_STORE=str(root / "targets"), CX_SDK_STORE=str(root / "sdk"),
                        CX_MODULE_CACHE=str(root / "modules"), CX_MUST_NOT_LEAK=PRIVATE,
                        GIT_TERMINAL_PROMPT="0", GIT_CONFIG_GLOBAL=os.devnull,
                        GIT_CONFIG_NOSYSTEM="1", GIT_ALLOW_PROTOCOL="file")
        if args.cxc:
            self.env["CX_CXC"] = str(args.cxc)
        self.host_tools = root / "host-tools"
        if args.bwrap:
            self.host_tools.mkdir()
            shutil.copy2(args.bwrap, self.host_tools / "bwrap")
        self.compiler_tools = root / "compiler-tools"
        self.tool_inputs = {}
        if args.binutils:
            self.compiler_tools.mkdir()
            for name in ("as", "ld"):
                source = args.binutils / name
                destination = self.compiler_tools / name
                shutil.copy2(source, destination)
                check(digest(source) == digest(destination), "compiler tool copy changed")
                self.tool_inputs[name] = {"source": str(source), "sha256": digest(source)}
        if args.bwrap:
            self.tool_inputs["bwrap"] = {"source": str(args.bwrap), "sha256": digest(args.bwrap)}
        self.validator = None
        if args.validate:
            from jsonschema import Draft202012Validator
            schema = Path(__file__).resolve().parents[1] / "schema/automation.schema.json"
            self.validator = Draft202012Validator(json.loads(schema.read_bytes()))

    def run(self, project, *arguments, status=0):
        command = [self.args.cx, *map(str, arguments), "--json"]
        if arguments[0] != "target":
            command.append("--offline")
        if arguments[0] in ("change", "test", "build"):
            command += ["-j", "1"]
        env = self.env
        if project.name == "host" and arguments[:2] == ("change", "compare") and self.args.bwrap:
            env = dict(env, PATH=str(self.host_tools))
            if self.args.binutils:
                env["COMPILER_PATH"] = str(self.compiler_tools)
                # CX also identifies the selected linker through PATH. This
                # producer prefix has no bundled host tools, so name the two
                # reviewed tools explicitly rather than inherit the host PATH.
                env["PATH"] += os.pathsep + str(self.compiler_tools)
        result = subprocess.run(command, cwd=project, env=env, input=b"",
                                capture_output=True, timeout=self.args.timeout)
        check(result.returncode in (0, 1) if status is None else result.returncode == status,
              (arguments, result.returncode, result.stdout[-1400:], result.stderr[-700:]))
        check(PRIVATE.encode() not in result.stdout and PRIVATE.encode() not in result.stderr,
              "private compiler source or environment leaked into review output")
        data = json.loads(result.stdout)
        if self.validator:
            error = next(self.validator.iter_errors(data), None)
            check(not error, (error.json_path, error.message[:1200]) if error else "")
        self.commands.append({"arguments": list(map(str, arguments)), "exitCode": result.returncode,
                              "path": "bwrap-and-binutils-only" if env["PATH"] else "empty"})
        self.reports.append(data)
        print(f"{len(self.commands):02} {' '.join(map(str, arguments[:3]))} {result.returncode}", flush=True)
        return data

    def expect(self, ok, name, detail=""):
        check(ok, (name, detail))
        self.checks.append(name)

    def fixtures(self):
        mirror = self.root / "mirror"
        bodies = {
            "oldpixel": "inline int red(){return 42;}\n",
            "newpixel": "inline int red(){return 6*7;}\n",
            "badpixel": "inline int red(){return 7;}\n",
            "hostpixel": f'#if defined(__wasi__)\n#error {PRIVATE} requires a host runtime\n#endif\n'
                         "inline int red(){return 42;}\n",
            "exceptpixel": "inline int red(){try {throw 42;} catch(int value){return value;}}\n",
        }
        formulas = []
        for name, body in bodies.items():
            output = io.BytesIO()
            with zipfile.ZipFile(output, "w") as archive:
                archive.writestr(f"{name}/include/pixel.hpp", "#pragma once\n" + body)
            sha = hashlib.sha256(output.getvalue()).hexdigest()
            put(mirror / "archives" / sha, output.getvalue())
            formulas.append({"name": name, "tap": "homebrew/core",
                             "versions": {"stable": "1.2.3"},
                             "urls": {"stable": {"url": f"https://example.invalid/{name}.zip",
                                                 "checksum": sha}}})
        put(mirror / "formula.json", json.dumps(formulas))
        return mirror

    def project(self, name, mirror, dependency="oldpixel", wasm_exceptions=None):
        project = self.root / name
        config = '[package]\nname="viewer"\n[safety]\nmode="legacy"\n'
        if wasm_exceptions is not None:
            config += f'[wasm]\nexceptions={str(wasm_exceptions).lower()}\n'
        put(project / "cx.toml", config)
        put(project / "src/main.cpp", "int main(){return 0;}\n")
        put(project / "tests/uses.cpp", '#include <pixel.hpp>\nint main(){return red()!=42;}\n')
        self.run(project, "add", f"linuxbrew:{dependency}@1.2.3", "--as", "codec", "--index-dir", mirror)
        return project

    def save(self, project, name, mirror, *options, choices=None):
        choices = choices or ["newpixel", "badpixel", "hostpixel", "exceptpixel"]
        alternatives = [part for choice in choices
                        for part in ("--dependency", f"codec=homebrew:{choice}@1.2.3")]
        # Target and Wasm switches are part of the lock request identity.
        self.run(project, "lock", "--index-dir", mirror, *options)
        saved = self.run(project, "change", "save", name, "--locked", "--filter", "uses",
                         "--index-dir", mirror, *options, *alternatives)
        if not options:
            self.expect(all(saved["options"][k] == v for k, v in {
                "wasmExports": [], "wasmExceptions": False,
                "wasmSimd": False, "wasmReactor": False}.items()),
                name + ": frozen host defaults")
        return saved

    def compare(self, project, saved, *, status):
        before = protected(project)
        report = self.run(project, "change", "compare", saved["name"], "--require-id", saved["id"],
                          "--all-dependencies", status=status)
        self.expect(before == protected(project) and not report["applied"],
                    saved["name"] + ": comparison preserves sources and installed closure")
        return report, {r["name"].split(":", 1)[1].split("@", 1)[0]: r
                        for r in report["candidates"]}

    def context(self, report, rows, target, runner):
        self.expect(report["reference"]["target"] == target and
                    report["reference"]["execution"] == runner and
                    all(r["target"] == target and r["execution"] == runner for r in rows.values()),
                    target + ": explicit reference and candidate execution context")
        self.expect(rows["newpixel"]["status"] == "eligible" and
                    rows["newpixel"]["dependency"]["behavior"] == "passed" and
                    rows["newpixel"]["dependency"]["coverage"]["shared"] == ["test/viewer/uses"],
                    target + ": matching API has executed shared include evidence", rows["newpixel"])
        self.expect(rows["badpixel"]["status"] == "rejected" and
                    rows["badpixel"]["dependency"]["behavior"] == "failed" and
                    rows["badpixel"]["cases"]["viewer/uses"]["status"] == "failed",
                    target + ": wrong behavior cannot pass the same API", rows["badpixel"])

    def exercise(self):
        mirror = self.fixtures()
        host = self.project("host", mirror)
        wasi = self.project("wasi", mirror, wasm_exceptions=False)
        installed = self.run(wasi, "target", "add", TARGET, "--from", self.args.wasi_pack,
                             "--sha256", self.args.wasi_sha256)
        native = self.save(host, "native", mirror)
        wasm = self.save(wasi, "simd", mirror, "--target", TARGET,
                         "--wasm-simd", "--wasm-export", "main")
        self.expect(wasm["options"]["wasmSimd"] and wasm["options"]["wasmExports"] == ["main"],
                    "WASI SIMD and export choices frozen")
        except_project = self.project("exceptions", mirror)
        exceptions = self.save(except_project, "exceptions", mirror, "--target", TARGET,
                               "--wasm-exceptions", choices=["exceptpixel"])
        self.expect(exceptions["options"]["wasmExceptions"], "WASI exception selection frozen")
        reactor = self.save(wasi, "reactor", mirror, "--target", TARGET, "--wasm-reactor",
                            choices=["newpixel", "badpixel"])
        self.expect(reactor["options"]["wasmReactor"], "WASI reactor selection frozen")
        unavailable = self.project("unavailable", mirror, "hostpixel")
        missing = self.save(unavailable, "missing", mirror, "--target", TARGET,
                            choices=["newpixel"])
        mirror.rename(self.root / "unavailable-mirror")
        report, rows = self.compare(host, native, status=1)
        self.context(report, rows, report["host"], "native")
        self.expect(rows["hostpixel"]["status"] == rows["exceptpixel"]["status"] == "eligible",
                    "host runtime and exception implementations execute on host")
        report, rows = self.compare(wasi, wasm, status=1)
        self.context(report, rows, TARGET, "wasmtime")
        self.expect(report["conditions"]["wasmSimd"] and
                    report["conditions"]["wasmExports"] == ["main"],
                    "compare restores SIMD and exports without repeating CLI flags")
        for name in ("hostpixel", "exceptpixel"):
            row = rows[name]
            self.expect(row["status"] == row["testStatus"] == "not-run" and
                        row["errorCode"] == "compiler" and row["cases"] == {} and
                        row["dependency"]["behavior"] == "insufficient" and
                        "cx[compiler]" in row["reason"],
                        name + ": unavailable WASI capability retains bounded error evidence", row)
        report, rows = self.compare(except_project, exceptions, status=0)
        self.expect(report["conditions"]["wasmExceptions"] and
                    rows["exceptpixel"]["status"] == "eligible" and
                    rows["exceptpixel"]["execution"] == "wasmtime",
                    "restored WASI exception capability executes the same implementation")
        refusal = self.run(wasi, "change", "compare", wasm["name"], "--require-id", wasm["id"],
                           "--wasm-export", "different_export", status=1)
        self.expect(refusal["error"]["code"] == "change", "conflicting export request refused")
        refusal = self.run(wasi, "change", "compare", wasm["name"], "--require-id", wasm["id"],
                           "--wasm-exceptions", status=1)
        self.expect(refusal["error"]["code"] == "change", "unfrozen exception request refused")
        report, rows = self.compare(unavailable, missing, status=1)
        self.expect(report["reference"]["status"] == "not-run" and
                    report["reference"]["errorCode"] == "compiler" and
                    report["reference"]["target"] == TARGET and
                    report["reference"]["execution"] == "wasmtime" and
                    rows["newpixel"]["testStatus"] == "passed" and
                    rows["newpixel"]["status"] == "not-run" and
                    rows["newpixel"]["dependency"]["behavior"] == "insufficient",
                    "missing reference capability cannot authorize a passing candidate", report)
        # Test links deliberately retain a command harness, including _start,
        # when the application itself selects a reactor. A wrong implementation
        # must therefore execute and fail rather than pass on instantiation.
        report, rows = self.compare(wasi, reactor, status=1)
        self.expect(report["conditions"]["wasmReactor"] and
                    report["reference"]["status"] == "passed" and
                    rows["newpixel"]["status"] == "eligible" and
                    rows["badpixel"]["status"] == "rejected" and
                    rows["badpixel"]["testStatus"] == "failed" and
                    rows["badpixel"]["cases"]["viewer/uses"]["status"] == "failed",
                    "reactor choice preserves a command test harness with correct rejection", report)
        return {"targetInstall": installed, "commands": self.commands,
                "checks": self.checks, "reports": self.reports,
                "nativeCompilerTools": self.tool_inputs}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", type=Path, required=True)
    parser.add_argument("--cxc", type=Path)
    parser.add_argument("--bwrap", type=Path, default=shutil.which("bwrap"),
                        help="explicit native sandbox tool for the restricted host execution PATH")
    parser.add_argument("--binutils", type=Path,
                        default=Path(shutil.which("as")).parent if shutil.which("as") else None,
                        help="explicit as/ld directory for the hosted GNU backend via COMPILER_PATH")
    parser.add_argument("--wasi-pack", type=Path, required=True)
    parser.add_argument("--wasi-sha256", required=True)
    parser.add_argument("--tmp", type=Path)
    parser.add_argument("--timeout", type=int, default=720)
    parser.add_argument("--validate", action="store_true")
    parser.add_argument("--out", type=Path)
    args = parser.parse_args()
    args.cx = args.cx.resolve(strict=True)
    args.wasi_pack = args.wasi_pack.resolve(strict=True)
    if args.cxc:
        args.cxc = args.cxc.resolve(strict=True)
    if args.bwrap:
        args.bwrap = Path(args.bwrap).resolve(strict=True)
    if args.binutils:
        args.binutils = args.binutils.resolve(strict=True)
        check(all((args.binutils / name).is_file() for name in ("as", "ld")),
              "the selected binutils directory needs as and ld")
    check(os.name == "nt" or args.bwrap, "native dependency trials need an explicit bwrap tool")
    check(digest(args.wasi_pack / "toolchain.json") == args.wasi_sha256, "target pack pin mismatch")
    if args.tmp:
        args.tmp.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="cx-dependency-wasi-", dir=args.tmp) as temporary:
        details = Trial(args, Path(temporary)).exercise()
    summary = {"format": "cx-dependency-wasi/1", "cxSha256": digest(args.cx),
               "wasiManifestSha256": args.wasi_sha256, "staticAndWasiPath": "empty",
               "nativeExecutionPath": "bwrap-and-binutils-only" if args.bwrap else "empty",
               "upstreamAvailableDuringCompare": False, **details}
    if args.cxc:
        summary["cxcSha256"] = digest(args.cxc)
    if args.out:
        args.out.write_text(json.dumps(summary, indent=2) + "\n", encoding="utf8")
    print(f"Passed {len(details['checks'])} host/WASI checks in {len(details['commands'])} commands")


if __name__ == "__main__":
    main()
