#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Derive a relocatable CXC-only installation from a pinned full CX SDK.

This is a release tool. No Python interpreter or archive loader runs during
normal compiler use. It never runs a program from the input distribution.
"""
import argparse
from collections import Counter, deque
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import posixpath
import re
import runpy
import shutil
import subprocess
import tempfile
import zipfile


def sha(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def valid(name):
    p = PurePosixPath(name)
    if (not name or p.is_absolute() or p.as_posix() != name or ".." in p.parts or
            name == "." or any(c in name for c in "\\:\0\r\n")):
        raise ValueError("invalid manifest path " + repr(name))
    return name


def cxc_component(name, win):
    # Keep the driver, target headers, runtime, GNU bootstrap inputs and
    # notices. The shared driver embeds the native compiler as a backend.
    file = posixpath.basename(name)
    if name.startswith("bin/"):
        if win:
            return file not in {"gcov.exe", "gcov-tool.exe", "gcov-dump.exe", "cpp.exe", "cxc-native.exe"}
        return file in {"cxc", "gcc", "g++"}
    if name.startswith("libexec/gcc/"):
        return file in {"cc1", "cc1plus", "collect2", "liblto_plugin.so", "lto-wrapper",
                        "cc1.exe", "cc1plus.exe", "collect2.exe", "lto-wrapper.exe"} or file.endswith(".dll")
    if name.startswith("lib/gcc/"):
        return not any(p in name for p in ("/plugin/", "/install-tools/", "/testsuite/"))
    if name.startswith("lib64/"):
        return file.startswith(("libstdc++", "libsupc++", "libgcc", "libatomic", "libgomp")) and \
            not file.endswith((".py", ".la"))
    if name.startswith("lib/") and win:
        # The desktop import libraries remain available. API subsets for
        # Store, OneCore and Nano Server are part of the full Windows SDK.
        return not file.startswith(("libonecore", "libwindowsapp", "libnanosrv", "libmincore"))
    return name.startswith(("lib/", "include/", "share/cxc/")) or "license" in name.lower()


def component(name, win):
    prefix = "" if win else "sdk/usr/"
    cxc = "lib/cxc/" if win else "sdk/usr/lib/cx/lib/cxc/"
    if name.startswith(cxc):
        return "compiler" if cxc_component(name[len(cxc):], win) else None
    n = name.removeprefix(prefix)
    if n.startswith("share/licenses/") or "license" in n.lower():
        return "notices"
    if win:
        if n in ("windows-lock.json", "self-host.json", "bin/cx.exe"):
            return "cx"
        if n.startswith(("cx-index/", "support/", "schema/", "third_party/", "examples/")):
            return "cx"
        # Retain git.exe under GIT_EXEC_PATH too. When users invoke the
        # bundled Git by absolute path, commit can spawn a child without
        # the SDK bin on PATH. Follow PE imports for sh and diff below.
        if n.startswith(("etc/ssl/", "share/git-core/")) or n in (
                "bin/git.exe", "libexec/git-core/git.exe", "bin/curl.exe", "bin/bsdtar.exe", "bin/zstd.exe",
                "libexec/git-core/git-remote-https.exe", "libexec/git-core/git-remote-http.exe",
                "libexec/git-core/git-upload-pack.exe", "bin/git-upload-pack.exe",
                "msys/usr/bin/sh.exe", "msys/usr/bin/diff.exe"):
            return "packages"
        # The archive and split-debug actions look up these two by name.
        # Other native binutils are selected next to the CXC driver.
        if n in {"bin/ar.exe", "bin/objcopy.exe"}:
            return "binutils"
        return None
    if name in {"bin/cx", "bin/cxc"} or n in {"bin/cx", "bin/bwrap", "lib/cx/bin/cx", "lib/cx/self-host.json"}:
        return "cx"
    if n in {"lib/libtinfo.so.6", "lib/libgcc_s.so.1"}:
        return "sysroot"
    if n in {"lib/wsl/.mount", "lib/cx-host/.mount", "lib/cx-nvidia/.mount"}:
        return "cx"
    if n.startswith(("lib/cx/cx-index/", "lib/cx/examples/", "lib/cx/support/", "lib/cx/schema/",
                     "lib/cx/third_party/")):
        return "cx"
    if n.startswith("include/"):
        if n.startswith(("include/llvm", "include/clang", "include/c++/", "include/openssl/",
                         "include/python", "include/unicode/", "include/boost/")):
            return None
        return "headers"
    if n.startswith("bin/"):
        return "packages" if n[4:] in {
            "ar", "as", "bash", "basename", "cat", "cp", "curl", "diff", "dirname", "env", "find",
            "git", "git-upload-pack", "grep", "gzip", "ld", "mkdir", "nm", "objcopy", "objdump",
            "ranlib", "readelf", "rm", "sed", "sh", "size", "strip", "tar", "timeout", "uname", "zstd",
        } else None
    if n.startswith(("lib/git-core/", "lib/ldscripts/")):
        return "packages"
    if n.startswith("lib/") and n.count("/") == 1:
        f = n[4:]
        if f.startswith(("libstdc++", "libsupc++", "libatomic", "libgomp", "libgcc",
                         "libasan", "libtsan", "liblsan", "libubsan", "libsanitizer",
                         "libitm", "libquadmath", "libLLVM", "libclang")):
            return None
        if f.endswith((".o", ".a")) or f.startswith((
                "ld-linux-", "libc.", "libm.", "libmvec.", "libutil.", "libanl.", "libnss_",
                "libdl.", "librt.", "libpthread.", "libresolv.", "libBrokenLocale.", "libthread_db.")):
            return "sysroot"
    return None


def imports(path, win, executable):
    """Read a host or target dynamic table without executing the input binary."""
    if win and path.suffix.lower() not in {".exe", ".dll"}:
        return []
    if not win and not executable and ".so" not in path.name:
        return []
    with path.open("rb") as stream:
        sig = stream.read(4)
    if win and sig[:2] == b"MZ":
        cmd, flag, pattern = "objdump", "-p", r"DLL Name:\s*(\S+)"
    elif not win and sig == b"\x7fELF":
        cmd, flag, pattern = "readelf", "-dW", r"\(NEEDED\).*?\[([^]]+)\]"
    else:
        return []
    report = subprocess.check_output([cmd, flag, str(path)], text=True, errors="replace",
                                     env={**os.environ, "LC_ALL": "C"}, timeout=120)
    return sorted(set(re.findall(pattern, report, re.I)))


def loader_path(lookup, name, dep, win):
    if win:
        dll = dep.lower()
        for folder in (posixpath.dirname(name).lower(), "bin", "lib/cxc/bin", "msys/usr/bin"):
            key = lookup.get(folder + "/" + dll)
            if key:
                return key
        if dll.startswith(("lib", "msys-", "zlib", "python", "llvm")):
            raise ValueError(f"missing private DLL {dep} required by {name}")
        return None
    # The launcher loads bwrap before the compiler's lib64 is mounted.
    for folder in ("sdk/usr/lib/", "sdk/usr/lib/cx/lib/cxc/lib64/"):
        if folder + dep in lookup:
            return folder + dep
    raise ValueError(f"missing ELF dependency {dep} required by {name}")


class Core:
    def __init__(self, source, digest):
        self.root = source.resolve(strict=True)
        manifest = self.root / "toolchain.json"
        if manifest.is_symlink() or not manifest.is_file() or manifest.stat().st_size > 64 << 20:
            raise ValueError("expected a regular toolchain.json")
        payload = manifest.read_bytes()
        if hashlib.sha256(payload).hexdigest() != digest:
            raise ValueError("unexpected full SDK manifest digest")
        self.index = json.loads(payload)
        if (self.index["format"] != "cx-sdk/1" or self.index.get("profile", "full") != "full" or
                not self.index.get("cxc") or self.index["platform"] not in ("windows-x64-gnu", "linux-x64")):
            raise ValueError("expected a full CXC-enabled SDK")
        self.win = self.index["platform"] == "windows-x64-gnu"
        self.pin = digest
        self.all = self.index["files"]
        self.selected = {}
        self.pending = None
        self.checked = set()
        self.lookup = {}
        for name in self.all:
            valid(name)
            key = name.lower() if self.win else name
            if key in self.lookup:
                raise ValueError("ambiguous SDK path " + name)
            self.lookup[key] = name
            group = component(name, self.win)
            if group:
                self.include(name, group)
        self.check_runtime()

    def check_runtime(self):
        prefix = "lib/cxc/" if self.win else "sdk/usr/lib/cx/lib/cxc/"
        metadata = prefix + "share/cxc/sdk.json"
        if metadata not in self.selected:
            raise ValueError("missing CXC component manifest")
        if "link" in self.all[metadata]:
            raise ValueError("expected a regular CXC component manifest")
        compiler = json.loads(self.checked_file(metadata).read_bytes())
        triple = "x86_64-w64-mingw32" if self.win else "x86_64-pc-linux-gnu"
        suffix = ".exe" if self.win else ""
        driver, native = "bin/cxc" + suffix, "bin/cxc-native" + suffix
        frontend = "libexec/gcc/" + triple + "/17.0.0/cc1plus" + suffix
        identity = {driver: "cxcDriverSha256", frontend: "cxcFrontendSha256",
                    "share/cxc/gcc-source.json": "cxcSourceSha256"}
        files = compiler.get("files")
        if (compiler.get("schema") != "cxc.sdk.v1" or
                compiler.get("host") != ("windows" if self.win else "linux") or
                compiler.get("profile", "full") != "full" or
                compiler.get("version") != self.index["cxc"] or
                compiler.get("triple") != triple or compiler.get("frontend") != frontend or
                not isinstance(files, dict) or
                not {native, "lib/cxc-bootstrap/inputs.json", "share/cxc/library.json",
                     *identity} <= files.keys()):
            raise ValueError("invalid CXC component manifest")
        # The standalone native entry point is redundant in Core. Verify
        # its original identity before deriving the smaller inventory.
        for rel, digest in files.items():
            full = prefix + valid(rel)
            if (not isinstance(digest, str) or not re.fullmatch("[a-f0-9]{64}", digest) or
                    self.all.get(full, {}).get("sha256") != digest or "link" in self.all[full] or
                    (rel in identity and self.index.get(identity[rel]) != digest) or
                    (rel != native and full not in self.selected) or full == metadata):
                raise ValueError("unverified CXC inventory entry " + rel)
        self.native = prefix + native
        self.metadata = metadata
        self.compiler = dict(compiler, profile="core", parentSha256=self.all[metadata]["sha256"],
                             files={key: digest for key, digest in files.items() if key != native})
        names = {"libcxc-freestanding.a", "libcxabi.a", "libcxrt.a", "freestanding.hpp", "runtime.cppm",
                   "std.cppm", "std.hpp", "memory.hpp", "vector.hpp", "string.hpp", "print.hpp",
                   "decimal.hpp", "ranges.hpp"}
        for module in ("async", "http", "json", "net", "process", "testing"):
            names.update({module + ".hpp", module + ".cppm"})
        for header in ("memory", "vector", "string", "format", "print", "charconv"):
            rel = "include/c++/17.0.0/cxlib/" + header
            full = prefix + rel
            if (rel not in compiler["files"] or full not in self.selected
                    or self.all[full].get("sha256") != compiler["files"][rel]):
                raise ValueError("unverified CXC standard header " + rel)
        for rel, digest in compiler["files"].items():
            filename = posixpath.basename(rel)
            if filename not in names:
                continue
            if filename.endswith(".a"):
                if not rel.startswith("lib/gcc/" + compiler["triple"] + "/"):
                    continue
            elif not rel.startswith("include/c++/") or not rel.endswith("/cx/" + filename):
                continue
            full = prefix + valid(rel)
            if full not in self.selected or self.all[full].get("sha256") != digest:
                raise ValueError("unverified CXC runtime input " + rel)
            names.remove(filename)
        if names:
            raise ValueError("incomplete CXC runtime: " + ", ".join(sorted(names)))

    def include(self, name, group):
        if name not in self.all:
            raise ValueError("missing dependency " + name)
        if name not in self.selected:
            self.selected[name] = group
            if self.pending is not None:
                self.pending.append(name)

    def checked_file(self, name):
        path = self.root / name
        if path.parent not in self.checked:
            if path.parent.resolve(strict=True) != path.parent:
                raise ValueError("aliased SDK directory " + name)
            self.checked.add(path.parent)
        entry = self.all[name]
        if "link" in entry:
            target = entry["link"]
            if (self.win or not path.is_symlink() or os.readlink(path) != target or
                    target.startswith("/") or not path.resolve(strict=True).is_relative_to(self.root)):
                raise ValueError("changed SDK symlink " + name)
            resolve = valid(posixpath.normpath(posixpath.join(posixpath.dirname(name), target)))
            self.include(resolve, "symlink")
            return path
        if (path.is_symlink() or not path.is_file() or path.stat().st_size != entry["size"] or
                sha(path) != entry["sha256"] or
                (not self.win and os.access(path, os.X_OK) != entry["executable"])):
            raise ValueError("changed SDK file " + name)
        return path

    def dependencies(self, name, path):
        for dep in imports(path, self.win, self.all[name]["executable"]):
            key = loader_path(self.lookup, name, dep, self.win)
            if key:
                self.include(key, "loader")

    def stage(self, tree):
        tree.mkdir()
        self.checked.clear()
        self.pending = deque(self.selected)
        self.checked_file(self.native)
        while self.pending:
            name = self.pending.popleft()
            source = self.checked_file(name)
            dest = tree / name
            dest.parent.mkdir(parents=True, exist_ok=True)
            if source.is_symlink():
                dest.symlink_to(self.all[name]["link"])
            else:
                shutil.copyfile(source, dest)
                if sha(dest) != self.all[name]["sha256"]:
                    raise ValueError("copy mismatch " + name)
                dest.chmod(0o755 if self.all[name]["executable"] else 0o644)
                self.dependencies(name, dest)
        for name, group in self.selected.items():
            if "link" in self.all[name] and not (tree / name).resolve(strict=True).is_relative_to(tree):
                raise ValueError("incomplete link " + name)
        if self.native in self.selected:
            raise ValueError("a retained component depends on the standalone native driver")
        # Only the staged inventory changes. Preserve full sizes and hashes
        # for the parent report, including the original nested descriptor.
        staged = {n: self.all[n] for n in self.selected}
        inner = tree / self.metadata
        inner.write_text(json.dumps(self.compiler, indent=2, sort_keys=True) + "\n",
                         encoding="utf-8", newline="\n")
        staged[self.metadata] = dict(self.all[self.metadata], size=inner.stat().st_size, sha256=sha(inner))
        manifest = dict(self.index, profile="core", parentSha256=self.pin, compiler="", clang="",
                        files=staged)
        manifest.pop("astGrep", None)
        # Keep the provenance of the unmodified CX driver and CXC binaries.
        # The full provider list identifies source packages, not a promise
        # that every external tool in them is available.
        manifest["tools"] = ["cx", "cxc", "git", "curl", "ar", "ld"]
        index = tree / "toolchain.json"
        index.write_text(json.dumps(manifest, sort_keys=True, separators=(",", ":")) + "\n",
                         encoding="utf-8", newline="\n")
        totals = Counter()
        for name, group in self.selected.items():
            totals[group] += staged[name].get("size", 0)
        report = {"schema": "cx.core/1", "platform": self.index["platform"],
                  "fullSha256": self.pin, "manifestSha256": sha(index), "files": len(self.selected),
                  "unpackedBytes": sum(totals.values()) + index.stat().st_size,
                  "fullBytes": sum(v.get("size", 0) for v in self.all.values()) +
                               (self.root / "toolchain.json").stat().st_size,
                  "groups": dict(totals),
                  "nativeBackend": {"entry": "cxc --backend=native", "omitted": self.native,
                                    "omittedBytes": self.all[self.native]["size"],
                                    "inventorySha256": staged[self.metadata]["sha256"],
                                    "parentInventorySha256": self.compiler["parentSha256"]}}
        if report["unpackedBytes"] >= report["fullBytes"]:
            raise ValueError("core profile did not remove optional components")
        return report


def archive(tree, output, win):
    if not win:
        runpy.run_path(str(Path(__file__).with_name("release.py")))["pack"](tree, output)
        return
    with zipfile.ZipFile(output, "x", compression=zipfile.ZIP_DEFLATED, compresslevel=6, allowZip64=True) as z:
        for file in sorted(tree.rglob("*")):
            if not file.is_file():
                continue
            entry = zipfile.ZipInfo("cx-sdk/" + file.relative_to(tree).as_posix(), (2026, 12, 20, 0, 0, 0))
            entry.create_system = 0
            entry.external_attr = 32
            entry.compress_type = zipfile.ZIP_DEFLATED
            z.writestr(entry, file.read_bytes(), compresslevel=6)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("source", type=Path, help="full, unpacked CX SDK")
    p.add_argument("--sha256", required=True, help="trusted SHA-256 of its toolchain.json")
    p.add_argument("--out", type=Path, required=True, help="new output directory")
    p.add_argument("--stage-only", action="store_true")
    args = p.parse_args()
    core = Core(args.source, args.sha256)
    out = args.out.resolve()
    if out.exists() or out.is_relative_to(core.root):
        raise ValueError("choose a fresh directory outside the SDK")
    out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=out.parent) as scratch:
        pending = Path(scratch) / "product"
        pending.mkdir()
        tree = pending / "cx-sdk"
        result = core.stage(tree)
        name = "cx-windows-x64-core" if core.win else "cx-linux-x64-core"
        if not args.stage_only:
            path = pending / (name + (".zip" if core.win else ".tar.zst"))
            archive(tree, path, core.win)
            result.update(file=path.name, archiveSha256=sha(path), bytes=path.stat().st_size)
        (pending / (name + ".toolchain.sha256")).write_text(result["manifestSha256"] + "  toolchain.json\n")
        (pending / (name + ".json")).write_text(json.dumps(result, sort_keys=True, indent=2) + "\n")
        pending.rename(out)
    print(json.dumps(result, sort_keys=True))


if __name__ == "__main__":
    main()
