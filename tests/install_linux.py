#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Real complete Linux installer lifecycle with isolated HOME and base tools."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import time


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    p = argparse.ArgumentParser(description=__doc__)
    for name in ("installer", "asset", "fixture-asset", "index", "archive", "work", "out"):
        p.add_argument("--" + name, type=Path, required=True)
    for name in ("record-sha256", "fixture-record-sha256", "index-sha256", "base-path"):
        p.add_argument("--" + name, required=True)
    p.add_argument("--linux-mode", choices=("namespace", "host-glibc"), required=True)
    p.add_argument("--validate", action="store_true")
    args = p.parse_args()
    source = Path(__file__).resolve().parents[1]
    root = args.work.resolve()
    root.mkdir(parents=True, exist_ok=True)
    if any(root.iterdir()):
        p.error("--work must be new or empty")
    home = root / "home"
    home.mkdir()
    prefix = root / "user prefix 中文 'quoted' $literal"
    original_rc = b"# existing user Bash configuration without final newline"
    (home / ".bashrc").write_bytes(original_rc)
    environment = {"PATH": args.base_path, "HOME": str(home), "SHELL": "/bin/bash",
                   "TERM": "dumb", "LC_ALL": "C.UTF-8", "CX_LINUX_MODE": args.linux_mode}
    rows, checks = [], []
    report = {"format": "cx.install-linux-lifecycle/2", "ok": False,
              "scope": "Current complete host including mandatory CXC-owned Cpp2; second SDK identity is a metadata-only installer lifecycle fixture, not another compiler generation",
              "work": str(root), "environment": environment, "responses": rows, "checks": checks,
              "sources": {str(f.relative_to(source)): sha(f) for f in
                          (Path(__file__), args.installer.resolve(), source / "install/result.schema.json",
                           source / "schema/automation.schema.json")}, "smokeReceipts": []}
    validators = {}
    if args.validate:
        import jsonschema
        for kind, path in (("installer", source / "install/result.schema.json"),
                           ("automation", source / "schema/automation.schema.json")):
            schema = json.loads(path.read_bytes())
            jsonschema.Draft202012Validator.check_schema(schema)
            validators[kind] = jsonschema.Draft202012Validator(schema)

    def active():
        path = prefix / "state/active"
        return path.read_text().strip() if path.exists() else ""

    def sdk_versions():
        return [path for path in (prefix / "toolchains").iterdir() if path.is_dir()]

    def check(value, label):
        assert value, (label, rows[-1] if rows else None)
        checks.append(label)

    def run(label, command, expected=0, kind=None, directory=root, empty_path=False):
        env = dict(environment)
        if empty_path:
            env["PATH"] = ""
        before = active()
        start = time.monotonic()
        proc = subprocess.run([str(x) for x in command], capture_output=True, text=True,
                              encoding="utf-8", errors="strict", env=env, cwd=directory, timeout=900)
        row = {"label": label, "arguments": [str(x) for x in command], "directory": str(directory),
               "exitCode": proc.returncode, "stdout": proc.stdout, "stderr": proc.stderr,
               "seconds": time.monotonic() - start, "externalPath": env["PATH"],
               "activeBefore": before, "activeAfter": active()}
        rows.append(row)
        if kind:
            row["response"] = json.loads(proc.stdout)
            if validators:
                validators[kind].validate(row["response"])
                row["validatedSchema"] = kind
        assert proc.returncode == expected, row
        return row

    def installer(*options):
        return ["/bin/sh", args.installer.resolve(), "--prefix", prefix, "--json", *options]

    def asset_options(asset, pin):
        return ["--offline", "--from", asset.resolve(), "--record-sha256", pin,
                "--channel", "preview", "--no-modify-path"]

    def smokes(label, digest):
        folder = prefix / "state/versions" / digest
        snapshot = {"label": label, "sdkSha256": digest, "files": {}}
        for name in ("smoke.log", "cpp2.json", "cpp2-smoke.log", "source-verify.json", "installed-verify.json"):
            path = folder / name
            snapshot["files"][name] = {"sha256": sha(path), "text": path.read_text()}
        report["smokeReceipts"].append(snapshot)
        check("Hello, smoke!" in snapshot["files"]["smoke.log"]["text"] and
              "Hello, smoke-cpp2!" in snapshot["files"]["cpp2-smoke.log"]["text"],
              label + " retains real successful ordinary and Cpp2 program output")

    try:
        first = run("install-official-archive", installer("--offline", "--index", args.index.resolve(),
                    "--index-sha256", args.index_sha256, "--archive", args.archive.resolve(),
                    "--channel", "preview"), kind="installer")
        official = first["response"]["sdkSha256"]
        check(first["response"]["format"] == "cx-install/2" and first["response"]["smokeTested"] and
              first["response"]["cpp2SmokeTested"] and active() == official,
              "official archive verifies both offline smokes before activation")
        smokes("official archive", official)
        marker = prefix / "user-notes.txt"
        marker.write_bytes(b"preserve unrelated user bytes\n")
        target = prefix / "targets/user-target.txt"
        target.write_bytes(b"preserve installed target data\n")
        cache = prefix / "user-cache/cache.bin"
        cache.parent.mkdir()
        cache.write_bytes(b"preserve user cache\n")
        cx = prefix / "bin/cx"
        row = run("empty-path-toolchain", [cx, "toolchain", "show", "--json"], kind="automation", empty_path=True)
        check(row["response"]["family"] == "cxc", "empty PATH selects the bundled CXC")
        row = run("empty-path-builtin-frontend", [cx, "tool", "cppfront", "--json"], kind="automation", empty_path=True)
        check(row["response"]["builtin"] and row["response"]["provider"] == "cxc",
              "empty PATH selects the CXC-owned built-in Cpp2 frontend")
        projects = root / "projects"
        projects.mkdir()
        source_pins = {}
        for name, cpp2 in (("ordinary-user", False), ("cpp2-user", True)):
            run("new-" + name, [cx, "new", name, "--cpp", "29", *(["--cpp2"] if cpp2 else [])], directory=projects)
            project = projects / name
            for path in project.rglob("*"):
                if path.is_file():
                    source_pins[str(path)] = sha(path)
            row = run("build-" + name, [cx, "build", "--offline", "-j1", "--json"], kind="automation", directory=project, empty_path=True)
            build = row["response"]
            check(build["compiler"]["family"] == "cxc" and build["compiled"] == 1 and build["cached"] == 0 and
                  all(Path(unit["arguments"][0]).is_relative_to(prefix / "toolchains" / official) and
                      "-std=c++29" in unit["arguments"] and "-fcx-safety=strict" in unit["arguments"]
                      for unit in build["units"]), name + " cold build uses the installed CXC with C++29 and Strict")
            if cpp2:
                check(all(unit["frontend"]["builtin"] and unit["frontend"]["executed"] for unit in build["units"]),
                      "Cpp2 cold build executes the CXC-owned frontend")
            row = run("run-" + name, [cx, "run", "--offline", "-j1"], directory=project, empty_path=True)
            check("Hello, " + name + "!" in row["stdout"], name + " actually compiles and runs offline with empty PATH")
        row = run("same-version-idempotent", [cx, "upgrade", *asset_options(args.asset, args.record_sha256), "--json"], kind="installer")
        check(row["response"]["current"] == official and row["response"]["previous"] == "" and
              len(sdk_versions()) == 1, "same-version install keeps one SDK and the same activation")
        smokes("same-version install", official)
        rc_after_install = (home / ".bashrc").read_bytes()
        for label, options, error in (
            ("bad-asset-digest", asset_options(args.asset, "0" * 64), "integrity"),
            ("wrong-version", [*asset_options(args.asset, args.record_sha256), "--version", "absent"], "version"),
            ("bad-index-digest", ["--offline", "--index", args.index.resolve(), "--index-sha256", "0" * 64,
                                   "--archive", args.archive.resolve(), "--channel", "preview"], "integrity")):
            row = run(label, installer(*options), expected=1, kind="installer")
            check(row["response"]["error"]["code"] == error and active() == official and
                  marker.read_bytes() == b"preserve unrelated user bytes\n", label + " preserves activation and user data")
        corrupt = root / "corrupt-asset"
        shutil.copytree(args.asset, corrupt, symlinks=True)
        changed = corrupt / "sdk/sdk/usr/lib/cx/bin/cx"
        with changed.open("ab") as stream:
            stream.write(b"changed fixture bytes")
        row = run("changed-package-bytes", installer(*asset_options(corrupt, args.record_sha256)), expected=1, kind="installer")
        check(row["response"]["error"]["code"] == "integrity" and active() == official,
              "changed SDK bytes fail before activation")
        row = run("upgrade-metadata-only-fixture", [cx, "upgrade", *asset_options(args.fixture_asset, args.fixture_record_sha256), "--json"], kind="installer")
        second = row["response"]["sdkSha256"]
        check(second != official and row["response"]["current"] == second and row["response"]["previous"] == official,
              "explicit lifecycle fixture activates atomically and retains previous SDK")
        smokes("metadata-only lifecycle fixture", second)
        check((home / ".bashrc").read_bytes() == rc_after_install,
              "upgrade leaves the PATH startup entry byte-identical")
        row = run("rollback", [cx, "upgrade", "--rollback", "--json"], kind="installer")
        check(row["response"]["current"] == official and row["response"]["previous"] == second,
              "rollback verifies and reactivates the official SDK")
        row = run("run-cpp2-after-rollback", [cx, "run", "--offline", "-j1"], directory=projects / "cpp2-user", empty_path=True)
        check("Hello, cpp2-user!" in row["stdout"], "rolled-back official SDK still runs the real user Cpp2 project")
        run("uninstall-keep-payload", [cx, "uninstall", "--json"], kind="installer")
        check(not active() and not cx.exists() and len(sdk_versions()) == 2,
              "uninstall withdraws selectors and activation while retaining both SDK payloads")
        check((home / ".bashrc").read_bytes() == original_rc, "uninstall restores original Bash startup bytes and EOF")
        run("purge-owned-payloads", installer("--uninstall", "--purge"), kind="installer")
        check(not sdk_versions(), "purge removes only verified owned SDK payloads")
        run("repeat-purge", installer("--uninstall", "--purge"), kind="installer")
        check(marker.read_bytes() == b"preserve unrelated user bytes\n" and target.read_bytes() == b"preserve installed target data\n" and
              cache.read_bytes() == b"preserve user cache\n" and all(sha(Path(path)) == digest for path, digest in source_pins.items()),
              "uninstall and purge preserve projects, user notes, target data and caches")
        report["officialSdkSha256"], report["fixtureSdkSha256"] = official, second
        report["projectSourceSha256"] = source_pins
        report["ok"] = True
    finally:
        report["responseCount"], report["checkCount"] = len(rows), len(checks)
        args.out.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(json.dumps({"ok": True, "calls": len(rows), "checks": len(checks)}))


if __name__ == "__main__":
    main()
