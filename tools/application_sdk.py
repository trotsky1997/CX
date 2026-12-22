#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Build a user distribution from a pinned CX core and a verified stage 2 pair.

Only the platform tools and sysroot come from the earlier user distribution.
The compiler, launcher, applications, runtime, index and schemas are replaced.
Runs on Linux for both ELF and PE releases. Never executes an input binary.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import runpy
import stat
import tempfile
import tomllib

HERE = Path(__file__).resolve().parent
SOURCE = HERE.parent
core = runpy.run_path(str(HERE / "core_sdk.py"))
compiler = runpy.run_path(str(HERE / "cxc_sdk.py"))
host_verification = runpy.run_path(str(HERE / "verify_host.py"))
verify = host_verification["verify"]
sha = core["sha"]
valid = core["valid"]


def clean_files(base, folder):
    root = base / valid(folder)
    if not root.is_dir() or root.resolve(strict=True) != root:
        raise ValueError("missing or linked source directory " + folder)
    for path in sorted(root.rglob("*")):
        rel = path.relative_to(root)
        if any(part.startswith(".") or part == "__pycache__" for part in rel.parts):
            continue
        if path.is_symlink():
            raise ValueError("linked resource " + str(rel))
        if not path.is_dir():
            yield valid(rel.as_posix())


def resources(source):
    """Pair install names with source names. Never sweep a project's working tree."""
    for folder, extensions in (("schema", {".json"}), ("support", {".hpp", ".h", ".cppm"}),
                               ("third_party/licenses", {".txt", ".md"})):
        for rel in clean_files(source, folder):
            name = folder + "/" + rel
            if Path(rel).suffix in extensions:
                yield name, name
    header = "third_party/include/nlohmann/json.hpp"
    yield header, header
    index = "cx-index/index.json"
    yield index, index
    seen = set()
    for package in json.loads((source / index).read_bytes())["packages"].values():
        for release in package["versions"]:
            entry = release["source"]
            project = valid(entry["project"])
            if "/" in project:
                raise ValueError("invalid built-in project " + project)
            suffix = project + ("" if entry["path"] == "." else "/" + valid(entry["path"]))
            output = "cx-index/sources/" + suffix
            if output in seen:
                continue
            seen.add(output)
            folder = output if (source / output).is_dir() else "examples/" + suffix
            for rel in clean_files(source, folder):
                if core["indexed_source"](rel):
                    yield output + "/" + rel, folder + "/" + rel


def platform_file(name, win):
    # Keep only foreign tools, SDK headers, their loader closure and notices.
    # The Windows compiler is also fully nested under lib/cxc/.
    if win:
        return name != "bin/cx.exe" and not name.startswith(
            ("cx-index/", "support/", "schema/", "lib/cxc/", "third_party/", "examples/"))
    return name.startswith("sdk/usr/") and not name.startswith("sdk/usr/lib/cx/")


def file_entry(origin, rel, win):
    path = origin / valid(rel)
    if path.parent.resolve(strict=True) != path.parent:
        raise ValueError("aliased input path " + rel)
    mode = path.lstat().st_mode
    if not stat.S_ISREG(mode):
        raise ValueError("nonregular release input " + rel)
    return {"size": path.stat().st_size, "sha256": sha(path),
            "executable": rel.endswith(".exe") if win else os.access(path, os.X_OK)}


def version(source, win):
    manifest = tomllib.loads((source / "packages/cx/cx.toml").read_text(encoding="utf-8"))
    value = manifest["package"]["version"] + "-dev"
    if 'CX_VERSION="' + value + '"' not in manifest["native"]["common"]["defines"]:
        raise ValueError("CX release version and compiled version disagree")
    return value if win else "cx " + value


class Application(core["Core"]):
    """Resolve each file directly in its verified input tree, then stage once."""

    def __init__(self, base, pin, host, cxc_source, source=SOURCE, *, windows_drives=None):
        self.root = base.resolve(strict=True)
        source = source.resolve(strict=True)
        host = host.resolve(strict=True)
        cxc_source = cxc_source.resolve(strict=True)
        self.roots = self.root, source, host, cxc_source
        previous, _ = core["pinned_index"](self.root, pin, "core")
        self.win = previous["platform"] == "windows-x64-gnu"
        system = "windows" if self.win else "linux"
        installed = {}
        proof = verify(host, system, source, cxc_source, compiler_files=installed,
                       windows_drives=windows_drives)
        if not proof.get("compilerTree"):
            raise ValueError("build both generations with compiler inventory checks before packaging")
        producer = (host / "self-host.json").read_bytes()
        if hashlib.sha256(producer).hexdigest() != proof["proofSha256"]:
            raise ValueError("changed self-host evidence")
        stage = json.loads(producer)["stage2"]
        kit = host / "lib/cxc"
        if kit.resolve(strict=True) != kit:
            raise ValueError("aliased compiler root")
        identity = compiler["inspect"](kit, system)
        home = "" if self.win else "sdk/usr/lib/cx/"
        suffix = ".exe" if self.win else ""
        entry = "bin/cx" + suffix
        if previous["entry"] != entry:
            raise ValueError("unexpected application entry")
        self.sources = {}
        inputs = {valid(k): v for k, v in previous["files"].items() if platform_file(k, self.win)}
        self.index = {"format": "cx-sdk/1", "platform": previous["platform"], "entry": entry,
                      "cx": version(source, self.win), "files": inputs, **identity}
        if self.win:
            self.index["components"] = "windows-lock.json"
            if inputs["windows-lock.json"]["sha256"] != sha(source / "tools/windows-lock.json"):
                raise ValueError("the Windows platform packages changed")
            required = ["bin/ar.exe", "bin/objcopy.exe", "bin/git.exe", "bin/bsdtar.exe", "bin/curl.exe"]
        else:
            self.index["packages"] = previous["packages"]
            if "archiveRuntime" in previous:
                runtime = previous["archiveRuntime"]
                if inputs["sdk/usr/lib/libarchive.so.13"]["sha256"] != runtime["librarySha256"]:
                    raise ValueError("invalid archive runtime record")
                self.index["archiveRuntime"] = runtime
            required = ["sdk/usr/bin/" + f for f in ("bwrap", "ar", "as", "ld", "git", "curl", "cx")]
            if inputs["sdk/usr/bin/cx"] != {"link": "../lib/cx/bin/cx"}:
                raise ValueError("unexpected CX launcher link")
            for launcher in ("bin/cx", "bin/cxc"):
                self.add(launcher, host, "bin/cx-launcher", expected=stage["launcher"]["sha256"])
        for name in required:
            if name not in inputs:
                raise ValueError("missing required platform file " + name)
        self.add(home + entry, host, entry, expected=stage["cx"]["sha256"])
        sdk = json.loads((kit / "share/cxc/sdk.json").read_bytes())
        for name, item in sorted(installed.items()):
            if core["cxc_component"](name, self.win) or name in sdk["files"]:
                path = home + "lib/cxc/" + valid(name)
                self.sources[path] = (kit, kit / name)
                inputs[path] = item
        # cx coverage must decode the data written by this exact compiler.
        reader = home + "lib/cxc/bin/gcov" + (".exe" if self.win else "")
        if reader not in inputs or not inputs[reader].get("executable"):
            raise ValueError("missing executable coverage reader " + reader)
        for name, original in resources(source):
            self.add(home + name, source, original)
        # The parent is a recipe for this release, independent of checkout paths.
        # Keep the input proof and the base's digest in the resulting manifest.
        self.provenance = {"format": "cx.application-inputs/1", "baseSha256": pin,
                           "selfHostSha256": proof["proofSha256"], "cxUnits": proof["cxUnits"],
                           "cxcUnits": proof["cxcUnits"], "cpp": proof["cpp"],
                           "compilerTree": proof["compilerTree"]}
        self.index["inputs"] = self.provenance
        payload = json.dumps(self.index, sort_keys=True, separators=(",", ":")).encode()
        self.manifest_size = len(payload)
        self.select(hashlib.sha256(payload).hexdigest())
        if not set(required).issubset(self.selected):
            raise ValueError("platform tools are missing from the staged profile")

    def add(self, name, root, rel, *, expected=None):
        if valid(name) in self.index["files"]:
            raise ValueError("conflicting application input " + name)
        entry = file_entry(root, rel, self.win)
        if expected and entry["sha256"] != expected:
            raise ValueError("changed application binary " + name)
        self.sources[name] = (root, root / rel)
        self.index["files"][name] = entry

    def source_path(self, name):
        return self.sources[name] if name in self.sources else super().source_path(name)

    def stage(self, tree):
        report = super().stage(tree)
        report["inputBytes"] = report.pop("fullBytes")
        report["inputManifestSha256"] = report.pop("fullSha256")
        report["inputs"] = self.provenance
        report["platformFiles"] = sum(name not in self.sources for name in self.selected)
        return report


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--base", type=Path, required=True, help="unpacked earlier core distribution")
    p.add_argument("--sha256", required=True, help="trusted SHA-256 of the base toolchain.json")
    p.add_argument("--host", type=Path, required=True, help="joint CX and CXC stage 2 prefix")
    p.add_argument("--cxc-source", type=Path, required=True)
    p.add_argument("--out", type=Path, required=True, help="new release directory")
    p.add_argument("--stage-only", action="store_true")
    p.add_argument("--windows-drive", action="append", metavar="DRIVE=ROOT",
                   help="explicit local root for a Windows receipt drive; repeat for each drive")
    args = p.parse_args()
    if os.name != "posix" or not re.fullmatch("[a-f0-9]{64}", args.sha256):
        p.error("use Linux and supply the pinned SHA-256")
    out = args.out.resolve()
    if out.exists() or args.out.is_symlink():
        p.error("choose a new release directory")
    try:
        drives = host_verification["parse_windows_drives"](args.windows_drive)
    except ValueError as error:
        p.error(str(error))
    plan = Application(args.base, args.sha256, args.host, args.cxc_source, windows_drives=drives)
    if any(out.is_relative_to(root) for root in plan.roots):
        p.error("choose a release directory outside the inputs")
    out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=out.parent) as temp:
        part = Path(temp) / "release"
        result = core["publish_plan"](plan, part, stage_only=args.stage_only)
        part.rename(out)
    print(json.dumps(result, sort_keys=True))


if __name__ == "__main__":
    main()
