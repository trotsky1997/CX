#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Replay WebAssembly cache, content and WASI permission checks with a real CX host."""

import argparse
from contextlib import contextmanager
from hashlib import sha256
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]
P1, P2, P3 = WASI = ("wasm32-wasi", "wasm32-wasip2", "wasm32-wasip3")
BARE = "wasm32-unknown-unknown"
ALL = (*WASI, BARE)
WINDOWS = os.name == "nt"
PRIVATE = "private-wasi-fixture"


def expect(ok, message):
    if not ok:
        raise RuntimeError(message)


def digest(file):
    h = sha256()
    with file.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            h.update(block)
    return h.hexdigest()


@contextmanager
def same_metadata(file, change):
    """Change bytes at the same path while retaining the original size and write time."""
    expect(file.is_file() and not file.is_symlink(), "expected a private regular file")
    stat = file.stat()
    old = file.read_bytes()
    new = change(old)
    expect(old != new and len(old) == len(new), "fixture must change bytes without resizing")

    def write(data):
        file.write_bytes(data)
        os.utime(file, ns=(stat.st_atime_ns, stat.st_mtime_ns))
        expect(file.stat().st_mtime_ns == stat.st_mtime_ns, "write time did not round trip")

    try:
        write(new)
        yield
    finally:
        if not file.is_file() or file.read_bytes() != old:
            write(old)


def change_archive(data):
    # Change a decimal archive member timestamp, leaving the object payload intact.
    expect(data.startswith(b"!<arch>\n") and len(data) > 68, "expected an ar archive")
    return data[:24] + (b"1" if data[24:25] != b"1" else b"2") + data[25:]


class Matrix:
    def __init__(self, args, root, report):
        self.args, self.root, self.report = args, root, report
        self.app = root / "two packages"
        self.store = root / "target store"
        self.outputs = {}
        self.original = {}
        self.env = {k: v for k, v in os.environ.items()
                    if k.upper() in ("COMSPEC", "SYSTEMROOT", "WINDIR", "PATHEXT", "LANG", "LC_ALL")}
        self.env.update(PATH="", HOME=str(root), TMPDIR=str(root), USERPROFILE=str(root),
                        TEMP=str(root), TMP=str(root), NO_COLOR="1", CX_MUST_NOT_LEAK=PRIVATE,
                        CX_TARGET_STORE=str(self.store), CX_SDK_STORE=str(root / "sdk store"))
        shutil.copytree(ROOT / "examples/wasm-aurora", self.app,
                        ignore=shutil.ignore_patterns(".cx", "cx.lock"))

    def call(self, case, *argv, target="", cwd=None, error="", runtime_failure=False):
        row = {"case": case, "target": target, "command": argv[0]}
        self.report["commands"].append(row)
        opts = ["--target", target] if target else []
        argv = list(argv)
        if "--" in argv:
            index = argv.index("--")
            argv[index:index] = opts
        else:
            argv.extend(opts)
        start = time.monotonic()
        result = subprocess.run([self.args.cx, "--json", *argv], cwd=cwd or self.app, env=self.env,
                                input=b"", capture_output=True, timeout=self.args.timeout)
        row.update(seconds=round(time.monotonic() - start, 3), exit=result.returncode)
        expect(PRIVATE.encode() not in result.stderr and PRIVATE.encode() not in result.stdout,
               "private environment value in diagnostics or output")
        try:
            doc = json.loads(result.stdout)
        except ValueError:
            raise RuntimeError(f"missing CX JSON, process status {result.returncode}") from None
        code = doc.get("error", {}).get("code", "") if isinstance(doc, dict) else ""
        if code:
            row["diagnostic"] = code
        if error:
            expect(result.returncode == 1 and code == error, f"expected {error}, got {code}")
        elif runtime_failure:
            expect(result.returncode != 0 and doc.get("ok") is False and doc.get("runner") == "wasmtime",
                   "runner accepted an insufficient resource limit")
        else:
            expect(result.returncode == 0, f"exit {result.returncode} {code}")
        print(f"{len(self.report['commands']):03} {case} {target} {result.returncode}", flush=True)
        return doc

    def install(self):
        if self.args.sdk_sha256:
            index = self.args.cx.parent.parent / "toolchain.json"
            expect(digest(index) == self.args.sdk_sha256, "host SDK digest mismatch")
            record = self.call("verify-host", "toolchain", "verify", "--sha256", self.args.sdk_sha256)[0]
            expect(record["id"] == self.args.sdk_sha256 and record["verification"] == "all files",
                   "incomplete host SDK verification")
            self.report["verifiedHostSdk"] = {"sha256": record["id"], "profile": record["profile"]}
        expected = self.args.sha256
        expect(digest(self.args.pack / "toolchain.json") == expected, "target digest mismatch")
        info = self.call("install", "target", "add", P3, "--from", self.args.pack,
                         "--sha256", expected)[0]
        self.installed = Path(info["path"]).resolve(strict=True)
        expect(self.installed.parent == self.store.resolve() and self.installed.name == expected
               and info["id"] == expected and info["verification"] == "all files",
               "CX did not install an isolated verified copy")
        self.call("verify", "target", "verify", P2, "--sha256", expected)

    def private_input(self, name):
        p = self.installed / name
        expect(p.is_file() and not p.is_symlink() and self.installed in p.resolve().parents
               and not p.samefile(self.args.pack / name), "fixture requires its own target copy")
        return p

    def check_link(self, case, target, build, mode):
        compiler = build["compiler"]
        expect(compiler["targetPack"] == self.args.sha256 and compiler["wasm"]["target"] == target,
               "wrong toolchain or target")
        link = build["linkDetails"]["app"]
        path = Path(build["outputs"]["app"]).resolve(strict=True)
        expect(self.app.resolve() in path.parents and path.suffix == ".wasm", "unexpected program path")
        fingerprint = digest(path)
        info = {"case": case, "target": target, "compiled": build["compiled"], "cached": build["cached"],
                "state": link["status"], "key": link["key"], "sha256": fingerprint}
        self.report["links"].append(info)
        expect(link["cacheable"] and len(link["key"]) == 64 and fingerprint == link["outputSha256"],
               "missing receipt or artifact disagrees with link record")
        if mode == "cold":
            expect((info["compiled"], info["cached"], info["state"]) == (2, 0, "linked"),
                   "cold build unexpectedly reused work")
            self.outputs[target] = path
            self.original[target] = info
            return
        old = self.original[target]
        expect(path == self.outputs[target], "product moved between builds")
        if mode == "edit":
            expect(info["compiled"] > 0 and info["state"] == "linked" and old["key"] != info["key"]
                   and old["sha256"] != fingerprint, "same-size source edit returned a stale product")
            return
        expect(info["compiled"] == 0 and info["cached"] == 2, "unchanged source was recompiled")
        expect(info["key"] == old["key"] and old["sha256"] == fingerprint,
               "unchanged inputs produced a different link receipt or different bytes")
        expect(info["state"] == mode, f"expected {mode}, got {info['state']} for {target}")

    def build(self, case, target, mode="cached", alias=None):
        doc = self.call(case, "build", "--release", "--locked", "--offline", "-j", "1",
                        target=alias or target)
        self.check_link(case, target, doc, mode)

    def batch(self, case, mode):
        opts = [] if mode == "cold" else ["--locked"]
        doc = self.call(case, "build", "--all-targets", "--release", "--offline", "-j", "1", *opts)
        expect(doc["passed"] == 4 and not doc["failed"] and
               {r["target"] for r in doc["targets"]} == set(ALL), "incomplete release matrix")
        for row in doc["targets"]:
            self.check_link(case, row["target"], row["build"], mode)
        expect(len(set(self.outputs.values())) == 4, "targets share an output path")
        expect(len({v["key"] for v in self.original.values()}) == 4, "targets share a link key")

    def run_product(self, case, target, expected, project=False):
        path = self.outputs[target]
        args = ["--invoke", "blend", "--", "16", "240", "128"] if target == BARE else []
        cmd = (["run", "--release", "--offline", "--locked", "-j", "1"] if project else
               ["wasm", "run", path])
        doc = self.call(case, *cmd, *args, target=target)
        text = str(expected) if target == BARE else "aurora " + str(expected)
        expect(doc["runner"] == "wasmtime" and doc["stdout"].strip() == text
               and doc["programSha256"] == digest(path), "unexpected guest output")
        self.report["commands"][-1]["value"] = expected

    def warm(self):
        self.batch("cold", "cold")
        lock = self.app / "cx.lock"
        expect(len(json.loads(lock.read_bytes())["requests"]) == 4, "target locks collided")
        original_lock = digest(lock)
        for target in ALL:
            self.build("warm", target)
            check = self.call("inspect", "wasm", "inspect", self.outputs[target], target=target)
            expect(check["valid"] and check["sha256"] == self.original[target]["sha256"],
                   "inspector read different bytes")
            if target in (P2, P3):
                expect(check["kind"] == "component" and
                       f"export wasi:cli/run@0.{target[-1]}." in check["wit"], "wrong component ABI")
            else:
                entry = "blend" if target == BARE else "_start"
                expect(check["kind"] == "module" and any(e["name"] == entry and e["kind"] == "function"
                       for e in check["exports"]), f"missing core export {entry}")
            self.run_product("project", target, 128, project=True)
            if target != BARE:
                doc = self.call("project-test", "test", "--offline", "--locked", "--release",
                                "--sandbox", "-j", "1", target=target)
                expect(doc["passed"] == 1 and not doc["failed"], "project test failed")
        self.build("preview1-alias", P1, alias="wasm32-wasip1")
        for n in range(self.args.repeats):
            for target in reversed(ALL):
                self.build("repeat-" + str(n + 1), target)
        expect(digest(lock) == original_lock, "locked run rewrote the lock file")

    def stamps(self):
        for target in WASI:
            triple = "wasm32-wasip1" if target == P1 else target
            self.touch(target, "archive", "share/wasi-sysroot/lib/" + triple + "/libc.a")
        self.touch(P2, "driver", "bin/clang++" + (".exe" if WINDOWS else ""))

    def touch(self, target, tag, name):
        file = self.private_input(name)
        before = file.stat()
        content = digest(file)
        times = (before.st_atime_ns, before.st_mtime_ns + 2_000_000_000)
        try:
            os.utime(file, ns=times)
            expect(file.stat().st_mtime_ns != before.st_mtime_ns and digest(file) == content,
                   "metadata-only edit did not run")
            self.build("touch-" + tag, target)
        finally:
            os.utime(file, ns=(before.st_atime_ns, before.st_mtime_ns))
        self.build("undo-touch-" + tag, target)

    def library_check(self):
        # A normal target lookup checks only designated entry points. The signal
        # shim is a separate implicit link input, selected by -lwasi-emulated-signal.
        member = "share/wasi-sysroot/lib/wasm32-wasip2/libwasi-emulated-signal.a"
        with same_metadata(self.private_input(member), change_archive):
            self.call("library-edit", "build", "--release", "--locked", "--offline", "-j", "1",
                      target=P2, error="integrity")
            self.call("verify-library-edit", "target", "verify", P2, error="integrity")
            expect(digest(self.outputs[P2]) == self.original[P2]["sha256"],
                   "invalid target changed an existing artifact")
        self.call("verify-library-restored", "target", "verify", P2)
        self.build("library-restored", P2)

    def source_edit(self):
        path = self.app / "math/src/math.cppm"
        with same_metadata(path, lambda b: b.replace(b"weight &= 255u", b"weight &= 127u")):
            self.batch("source-edit", "edit")
            for target in ALL:
                self.run_product("edited-program", target, 16)
        self.batch("source-restored", "restored")
        for target in ALL:
            self.run_product("restored-program", target, 128)

    def check_artifacts(self):
        def change(data):
            return data[:-1] + bytes([data[-1] ^ 1])

        # Never execute a damaged output. Verify recovery by the bytes on disk.
        for target, path in self.outputs.items():
            with same_metadata(path, change):
                self.build("damaged-output", target, "restored")
            self.build("verified-output", target)
        product = self.outputs[P2]
        key = self.original[P2]["sha256"]
        cached = self.app / ".cx/objects" / key[:2] / key[2:]
        expect(cached.is_file() and digest(cached) == key, "missing private cached product")
        with same_metadata(cached, change), same_metadata(product, change):
            self.build("damaged-cache-and-output", P2, "linked")
            expect(digest(cached) == key, "link did not repair the cache")
        self.build("verified-cache", P2)

    def guards(self):
        for target in (P2, P3):
            self.call("wrong-preview", "wasm", "validate", self.outputs[target],
                      target=P2 if target == P3 else P3, error="wasm")
            self.call("component-core-invoke", "wasm", "run", self.outputs[target],
                      "--invoke", "blend", target=target, error="wasm")
        self.call("bare-environment", "wasm", "run", self.outputs[BARE],
                  "--wasi-env", "MODE=test", "--invoke", "blend", target=BARE, error="wasm")
        self.call("fuel", "wasm", "run", self.outputs[P1], "--wasm-fuel", "1",
                  target=P1, runtime_failure=True)
        self.call("memory", "wasm", "run", self.outputs[P1], "--wasm-memory", "65536",
                  target=P1, runtime_failure=True)
        # Remove only the test installation's own runner. Restore it before
        # checking both inventory and guest output again.
        runner = self.private_input("bin/wasmtime" + (".exe" if WINDOWS else ""))
        saved = self.root / "held-runner"
        runner.rename(saved)
        try:
            self.call("runner-missing", "wasm", "run", self.outputs[P1], target=P1, error="integrity")
        finally:
            saved.rename(runner)
        if not WINDOWS:
            mode = runner.stat().st_mode
            try:
                runner.chmod(mode & ~0o111)
                self.call("runner-permission", "wasm", "run", self.outputs[P1],
                          target=P1, error="integrity")
            finally:
                runner.chmod(mode)
        self.call("verify-runner", "target", "verify", P1)
        self.run_product("runner-restored", P1, 128)

    def permissions(self):
        guest = self.root / "guest probe"
        shared = self.root / "host files"
        guest.mkdir()
        shared.mkdir()
        (guest / "src").mkdir()
        (guest / "cx.toml").write_text('[package]\nname = "probe"\ncpp = 23\n[safety]\nmode = "legacy"\n')
        (guest / "src/main.cpp").write_text(PROBE)
        (shared / "name").write_bytes(b"X")
        marker = shared / "marker"
        directory = str(shared) + "::/fixtures"
        for target in WASI:
            build = self.call("permission-build", "build", "--release", "--offline", "-j", "1",
                              target=target, cwd=guest)
            exe, = build["outputs"].values()
            cmd = ("wasm", "run", exe)
            closed = self.call("no-grants", *cmd, target=target)
            expect(closed["stdout"] == "empty:closed\n" and not marker.exists(), "ambient capability")
            expect(not closed["wasm"]["network"] and closed["wasm"]["directories"] == 0
                   and closed["wasm"]["environmentVariables"] == 0, "unexpected runtime policy")
            self.call("sandbox-reject", *cmd, "--sandbox", "--wasi-dir", directory,
                      target=target, error="permission")
            expect(not marker.exists(), "sandbox still wrote to host")
            exposed = self.call("granted", *cmd, "-v", "--wasi-dir", directory, "--wasi-env",
                                "MODE=read", "--wasi-env", "UNUSED=" + PRIVATE, target=target)
            expect(exposed["stdout"] == "read:X\n" and marker.read_bytes() == b"Y"
                   and exposed["wasm"]["directories"] == 1 and exposed["wasm"]["environmentVariables"] == 2,
                   "explicit grants were not honored")
            marker.unlink()
            revoked = self.call("revoked", *cmd, "--sandbox", target=target)
            expect(revoked["stdout"] == "empty:closed\n" and not marker.exists(), "grant leaked across runs")
            self.call("duplicate-env", *cmd, "--wasi-env", "MODE=a", "--wasi-env", "MODE=b",
                      target=target, error="wasm")
            self.call("duplicate-path", *cmd, "--wasi-dir", directory, "--wasi-dir", directory,
                      target=target, error="wasm")
            self.call("unnormalized-path", *cmd, "--wasi-dir", str(shared) + "::/a/../fixtures",
                      target=target, error="wasm")
        self.call("bare-directory", "wasm", "run", self.outputs[BARE], "--invoke", "blend",
                  "--wasi-dir", directory, target=BARE, error="wasm")


PROBE = r"""#include <cstdio>
#include <cstdlib>
int main() {
    if (std::getenv("CX_MUST_NOT_LEAK")) return 10;
    auto mode = std::getenv("MODE");
    std::printf("%s:", mode ? mode : "empty");
    auto input = std::fopen("/fixtures/name", "rb");
    auto marker = std::fopen("/fixtures/marker", "wb");
    if (!input && !marker) return std::puts("closed") < 0;
    if (!input || !marker) return 11;
    std::printf("%c\n", std::fgetc(input));
    std::fclose(input);
    std::fputc('Y', marker);
    return std::fclose(marker) != 0;
}
"""

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", type=Path, required=True, help="CX host executable")
    parser.add_argument("--sdk-sha256", help="also verify every file of this installed host SDK")
    parser.add_argument("--pack", type=Path, required=True, help="unpacked wasm32-wasi directory")
    parser.add_argument("--sha256", required=True, help="trusted toolchain.json SHA-256")
    parser.add_argument("--work", type=Path, required=True, help="parent of a disposable test workspace")
    parser.add_argument("--json", type=Path, required=True, help="result file, also written on failure")
    parser.add_argument("--timeout", type=int, default=600, help="seconds per command")
    parser.add_argument("--repeats", type=int, default=2, help="additional warm passes in reverse order")
    args = parser.parse_args()
    if args.timeout < 1 or args.repeats < 0:
        parser.error("timeout must be positive and repeats nonnegative")
    args.cx = args.cx.resolve(strict=True)
    args.pack = args.pack.resolve(strict=True)
    args.work.mkdir(exist_ok=True, parents=True)
    args.json.parent.mkdir(exist_ok=True, parents=True)
    report = {"format": "cx-wasm-matrix/1", "host": sys.platform, "targetPack": args.sha256,
              "hostSha256": digest(args.cx), "targets": ALL, "repeats": args.repeats,
              "commands": [], "links": [], "ok": False}
    try:
        with tempfile.TemporaryDirectory(prefix="cx wasm ", dir=args.work) as temp:
            matrix = Matrix(args, Path(temp).resolve(), report)
            matrix.install()
            matrix.warm()
            matrix.stamps()
            matrix.library_check()
            matrix.source_edit()
            matrix.check_artifacts()
            matrix.guards()
            matrix.permissions()
        report["ok"] = True
    except (RuntimeError, subprocess.TimeoutExpired, OSError, KeyError, ValueError) as exc:
        report["failure"] = str(exc)[:350] if isinstance(exc, RuntimeError) else type(exc).__name__
        raise
    finally:
        report["count"] = len(report["commands"])
        args.json.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(f"Passed {report['count']} WebAssembly checks with {len(report['links'])} link observations")


if __name__ == "__main__":
    main()
