#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Account for every file and provider in pinned full or core SDK trees.

This release tool reads ELF/PE import tables through the host's binutils.
It never starts programs from the two SDKs being compared.
"""
from __future__ import annotations
import argparse
from collections import Counter, defaultdict, deque
import hashlib
import json
import os
from pathlib import Path
import posixpath
import runpy
import stat
import sys


HERE = Path(__file__).resolve().parent
TREE = runpy.run_path(str(HERE / "core_sdk.py"))
ROLES = json.loads((HERE / "dependency-roles.json").read_bytes())
PROVIDERS = {key: role for role, info in ROLES.items() for key in info["inputs"]}


def category(path, win):
    lower = path.lower()
    name = posixpath.basename(lower)
    if "/licenses/" in lower or name.startswith(("copying", "copyright", "license", "notice")):
        return "notices"
    compiler = "lib/cxc/" if win else "sdk/usr/lib/cx/lib/cxc/"
    if lower.startswith(compiler):
        rel = lower.removeprefix(compiler)
        if rel.startswith("lib/cxc-bootstrap/"):
            return "cxc.bootstrap"
        if rel.startswith("include/"):
            return "cxc.headers"
        if name in ("cxc", "cxc.exe", "cxc-native", "cxc-native.exe"):
            return "cxc.drivers"
        if name.startswith(("cc1", "lto", "collect2", "gcc", "g++")) or rel.startswith(("libexec/", "bin/")):
            return "cxc.tools"
        if rel.startswith(("lib/", "lib64/")):
            return "cxc.runtime"
        return "cxc.other"
    if path in ("bin/cx", "bin/cxc"):
        return "cx.launcher"
    if path in ("bin/cx.exe", "sdk/usr/lib/cx/bin/cx"):
        return "cx.cli"
    if name in ("cx-clang-worker", "cx-clang-worker.exe"):
        return "cx.worker"
    rel = lower.removeprefix("sdk/usr/")
    if rel.startswith(("lib/cx/", "schema/", "third_party/", "cx-index/", "examples/", "support/")):
        return "cx.resources"
    if rel.startswith(("include/clang", "include/llvm", "lib/clang/", "lib/llvm", "share/clang", "share/llvm")):
        return "llvm.development"
    if name.startswith(("libclang", "libllvm", "ld.lld", "lld-link", "clang", "llvm-")):
        return "llvm.tools"
    if name.startswith("ast-grep"):
        return "ast-grep"
    if rel.startswith(("lib/cmake/", "share/cmake")) or name.startswith(("cmake", "ctest", "ninja", "pkgconf")):
        return "build.compatibility"
    if rel.startswith(("lib/python", "share/perl", "lib/perl", "share/tk", "share/tcl")) or name.startswith((
            "python", "perl", "libpython", "libperl", "libtcl", "libtk")):
        return "scripting"
    if rel.startswith(("msys/", "libexec/git", "lib/git", "share/git", "etc/ssl/")) or name.startswith(("git", "curl")):
        return "transport.shell"
    if name.startswith("gdb") or rel.startswith("share/gdb"):
        return "debug"
    if rel.startswith(("lib/gcc/", "include/c++/")) or name.startswith((
            "g++", "gcc", "libstdc++", "libubsan", "libasan", "libtsan", "liblsan", "libgcc")):
        return "gcc.compatibility"
    if rel.startswith(("include/", "lib/ldscripts/", "x86_64-w64-mingw32/")) or name.endswith((".a", ".o")):
        return "sysroot"
    if name.endswith(".dll") or ".so" in name:
        return "other.shared"
    if rel.startswith("bin/"):
        return "other.tools"
    return "other.assets"


def plain(p):
    meta = p.lstat()
    return stat.S_ISREG(meta.st_mode) and not (
        getattr(meta, "st_file_attributes", 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT)


class Inventory:
    def __init__(self, root, pin):
        self.root = root.resolve(strict=True)
        manifest = self.root / "toolchain.json"
        if not plain(manifest) or manifest.stat().st_size > 64 << 20:
            raise ValueError("invalid SDK manifest")
        raw = manifest.read_bytes()
        if hashlib.sha256(raw).hexdigest() != pin:
            raise ValueError("unexpected SDK manifest digest")
        self.pin = pin
        self.manifest_size = len(raw)
        self.index = json.loads(raw)
        if (self.index["format"] != "cx-sdk/1" or
                self.index["platform"] not in ("windows-x64-gnu", "linux-x64") or
                self.index.get("profile", "full") not in ("full", "core")):
            raise ValueError("expected a host SDK")
        self.win = self.index["platform"] == "windows-x64-gnu"
        self.files = self.index["files"]
        self.lookup = {}
        self.totals = Counter()
        self.counts = Counter()
        self.copies = defaultdict(list)
        self.links = {}
        self.import_cache = {}
        parents = set()
        for name in self.files:
            TREE["valid"](name)
            key = name.casefold() if self.win else name
            if key in self.lookup or name == "toolchain.json":
                raise ValueError("ambiguous SDK path " + name)
            self.lookup[key] = name
        for name, record in self.files.items():
            path = self.root / name
            if path.parent not in parents:
                if path.parent.resolve(strict=True) != path.parent:
                    raise ValueError("aliased SDK directory " + name)
                parents.add(path.parent)
            if "link" in record:
                target = record["link"]
                if (self.win or not path.is_symlink() or os.readlink(path) != target or
                        target.startswith("/") or not path.resolve(strict=True).is_relative_to(self.root)):
                    raise ValueError("invalid symlink " + name)
                self.links[name] = posixpath.normpath(posixpath.join(posixpath.dirname(name), target))
                continue
            if (not plain(path) or path.stat().st_size != record["size"] or
                    TREE["sha"](path) != record["sha256"]):
                raise ValueError("changed SDK payload " + name)
            bucket = category(name, self.win)
            self.totals[bucket] += record["size"]
            self.counts[bucket] += 1
            self.copies[record["sha256"]].append(name)

    def file(self, name):
        visited = set()
        while name in self.links:
            if name in visited:
                raise ValueError("cycle at " + name)
            visited.add(name)
            name = self.links[name]
        if name not in self.files:
            raise ValueError("missing file " + name)
        return name

    def graph(self, entry):
        seen, pending, external = {}, deque([entry]), set()
        while pending:
            name = self.file(pending.popleft())
            if name in seen:
                continue
            record = self.files[name]
            if name not in self.import_cache:
                self.import_cache[name] = TREE["imports"](self.root / name, self.win, record["executable"])
            imports = self.import_cache[name]
            seen[name] = {"bytes": record["size"], "imports": imports}
            for dep in imports:
                loaded = TREE["loader_path"](self.lookup, name, dep, self.win)
                if loaded:
                    pending.append(loaded)
                else:
                    external.add(dep)
        first = seen[self.file(entry)]
        return {"entry": entry, "bytes": first["bytes"], "direct": first["imports"],
                "loaderFiles": seen, "externalImports": sorted(external),
                "loaderBytes": sum(d["bytes"] for d in seen.values())}

    def providers(self):
        # A provider can supply headers or build inputs that a smaller profile
        # drops. Keep provenance separate from the loader graph above.
        if self.win:
            record = self.file("windows-lock.json")
            items = json.loads((self.root/record).read_bytes())["packages"]
        else:
            items = dict(self.index.get("packages", {}))
            if self.index.get("astGrep"):
                items["ast-grep"] = {"version": self.index["astGrep"]}
            if self.index.get("archiveRuntime"):
                recipe = self.index["archiveRuntime"]
                items["cx:libarchive"] = {"version": recipe["version"], "sha256": recipe["sourceSha256"]}
        rows = {}
        for name, record in items.items():
            base = name.split(":")[-1]
            if name.startswith("ast-grep:"):
                base = "ast-grep"
            rows[name] = {"role": PROVIDERS.get(base, "unreviewed"),
                          **{k: record[k] for k in ("version", "sha256", "license") if k in record}}
        return rows

    def report(self):
        home = "" if self.win else "sdk/usr/lib/cx/"
        suffix = ".exe" if self.win else ""
        binaries = {"cx": home+"bin/cx"+suffix, "cxc": home+"lib/cxc/bin/cxc"+suffix}
        native = home+"lib/cxc/bin/cxc-native"+suffix
        if self.index.get("profile", "full") == "full" or native in self.files:
            binaries["cxc-native"] = native
        if not self.win:
            binaries["launcher"] = "bin/cx"
        if self.index.get("profile", "full") == "full":
            binaries["cx-clang-worker"] = home+"bin/cx-clang-worker"+suffix
        graphs = {name: self.graph(path) for name, path in binaries.items()}
        repeats = sorted(((len(files)-1)*self.files[files[0]]["size"], sorted(files))
                         for files in self.copies.values() if len(files)>1)
        providers = self.providers()
        return {"platform": self.index["platform"], "profile": self.index.get("profile", "full"),
                "manifestSha256": self.pin, "manifestBytes": self.manifest_size,
                "regularFiles": sum(self.counts.values()), "links": len(self.links),
                "payloadBytes": sum(self.totals.values()),
                "installedBytes": sum(self.totals.values()) + self.manifest_size,
                "groups": {k: {"files": self.counts[k], "bytes": size} for k, size in self.totals.items()},
                "identicalBytes": sum(row[0] for row in repeats),
                "largestCopies": [{"extraBytes": n, "files": files[:10]} for n, files in repeats[-8:][::-1]],
                "providers": providers, "programs": graphs,
                "unreviewed": sorted(name for name, p in providers.items() if p["role"]=="unreviewed")}


def compare(old, now):
    if (old["platform"], old["profile"]) != (now["platform"], now["profile"]):
        raise ValueError("compare the same platform and SDK profile")

    def difference(a, b):
        return {"before": a, "after": b, "saved": a-b,
                "percentSaved": round(100*(a-b)/a, 3) if a else None}

    programs = {}
    for name in sorted(now["programs"].keys() | old["programs"].keys()):
        previous = old["programs"].get(name, {})
        row = now["programs"].get(name, {})
        programs[name] = {"bytes": difference(previous.get("bytes", 0), row.get("bytes", 0)),
                          "loaderBytes": difference(previous.get("loaderBytes", 0), row.get("loaderBytes", 0)),
                          "previousDirect": previous.get("direct", [])}
        if not previous:
            programs[name]["added"] = row["entry"]
        if not row:
            programs[name]["removed"] = previous["entry"]
    return {"previousManifestSha256": old["manifestSha256"], "programs": programs,
            **{k: difference(old[k], now[k]) for k in ("installedBytes", "payloadBytes", "regularFiles")},
            "groups": {k: difference(old["groups"].get(k,{}).get("bytes",0),
                                     now["groups"].get(k,{}).get("bytes",0))
                       for k in set(old["groups"]) | set(now["groups"])}}


def check(report, limit):
    imports = [x.lower() for x in report["programs"]["cx"]["direct"]]
    if any(x.startswith(("libuv", "libclang", "libllvm")) for x in imports):
        raise ValueError("unexpected direct CX loader requirement")
    if report["platform"].startswith("windows") and (any(x.startswith("libcrypto") for x in imports)
                                                    or "bcrypt.dll" not in imports):
        raise ValueError("expected BCrypt in Windows CX")
    if report["unreviewed"]:
        raise ValueError("unreviewed SDK providers: " + ", ".join(report["unreviewed"]))
    if limit is not None and report["programs"]["cx"]["bytes"] > limit:
        raise ValueError("CX binary exceeds the selected byte budget")


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("sdk", type=Path)
    p.add_argument("--sha256", required=True, help="trusted digest of toolchain.json")
    p.add_argument("--baseline", type=Path)
    p.add_argument("--baseline-sha256")
    p.add_argument("--check", action="store_true", help="check new dependency rules")
    p.add_argument("--max-cli-bytes", type=int, help="optional CI budget, implies --check")
    args = p.parse_args()
    if bool(args.baseline) != bool(args.baseline_sha256):
        p.error("supply both --baseline and --baseline-sha256")
    result = Inventory(args.sdk, args.sha256).report()
    if args.baseline:
        result["comparison"] = compare(Inventory(args.baseline, args.baseline_sha256).report(), result)
    if args.check or args.max_cli_bytes is not None:
        check(result, args.max_cli_bytes)
    print(json.dumps({"format": "cx-dependencies/1", **result, "roles": ROLES}, sort_keys=True, indent=2))


if __name__ == "__main__":
    try:
        main()
    except (ValueError, KeyError, OSError, TypeError) as error:
        sys.exit(str(error))
