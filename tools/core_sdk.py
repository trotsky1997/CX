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

CPP2 = runpy.run_path(str(Path(__file__).with_name("cxc_cpp2.py")))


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
    # A user project needs the compiler and target runtime. Rebuilding
    # the compiler driver is a separate operation in the release tree.
    if name.startswith("lib/cxc-bootstrap/"):
        return False
    file = posixpath.basename(name)
    if name == "libexec/cxc/cppfront" + (".exe" if win else ""):
        return True
    if name.startswith("bin/"):
        if win:
            return file not in {"gcov-tool.exe", "gcov-dump.exe", "cpp.exe", "cxc-native.exe"}
        return file in {"cxc", "gcc", "g++", "gcov"}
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


def indexed_source(rel):
    return rel.startswith("src/") or rel in ("cx.toml", "LICENSE", "LICENSE.md", "LICENSE.txt",
                                             "COPYING", "NOTICE") or (
        rel.startswith("cx.") and rel.endswith(".toml") and "/" not in rel)


def is_development_file(name):
    return ("/cxc-bootstrap/" in "/" + name or name.endswith("/self-host.json")
            or name == "self-host.json" or name.startswith(("examples/", "sdk/usr/lib/cx/examples/")))


def component(name, win):
    prefix = "" if win else "sdk/usr/"
    cxc = "lib/cxc/" if win else "sdk/usr/lib/cx/lib/cxc/"
    if name.startswith(cxc):
        return "compiler" if cxc_component(name[len(cxc):], win) else None
    n = name.removeprefix(prefix)
    if is_development_file(name):
        return None
    if n.startswith("share/licenses/") or "license" in n.lower():
        return "notices"
    if win:
        if n in ("windows-lock.json", "bin/cx.exe"):
            return "cx"
        if n.startswith(("cx-index/", "support/", "schema/", "third_party/")):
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
    if name in {"bin/cx", "bin/cxc"} or n in {"bin/cx", "bin/bwrap", "lib/cx/bin/cx"}:
        return "cx"
    if n in {"lib/libtinfo.so.6", "lib/libgcc_s.so.1"}:
        return "sysroot"
    if n.startswith("lib/") and n[4:] in LINUX_LINKER_NAMES.values():
        # Runtime SONAMEs are also inputs of the native CX devel link.
        return "sysroot"
    if n in {"lib/wsl/.mount", "lib/cx-host/.mount", "lib/cx-nvidia/.mount"}:
        return "cx"
    if n.startswith(("lib/cx/cx-index/", "lib/cx/support/", "lib/cx/schema/",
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
        if f.endswith((".o", ".a")) or f.startswith(GLIBC_NAMES):
            return "sysroot"
    return None


GLIBC_NAMES = ("ld-linux-", "libc.", "libm.", "libmvec.", "libutil.", "libanl.", "libnss_",
               "libdl.", "librt.", "libpthread.", "libresolv.", "libBrokenLocale.", "libthread_db.")


# Keep the package's ABI-specific runtime SONAME; never guess a version
# by glob, search an external directory or copy a host library.
LINUX_LINKER_NAMES = {
    "libarchive.so": "libarchive.so.13",
    "libsqlite3.so": "libsqlite3.so.0",
    "libyaml.so": "libyaml-0.so.2",
}


class SdkLinkerNameError(ValueError):
    """The staged Linux SDK cannot expose its required native linker names."""


def native_linker_names(staged, tree):
    """Create relative native linker-name aliases from the staged SONAMEs."""
    tree = tree.resolve(strict=True)
    directory = "sdk/usr/lib/"
    lib = tree / directory
    if not lib.is_dir() or lib.resolve(strict=True) != lib:
        raise SdkLinkerNameError("missing or aliased SDK library directory")
    planned = {}
    for name, soname in LINUX_LINKER_NAMES.items():
        key, runtime = directory + name, directory + soname
        target, alias = tree / runtime, tree / key
        if runtime not in staged:
            raise SdkLinkerNameError("missing staged SDK runtime " + runtime)
        try:
            real = target.resolve(strict=True)
        except (OSError, RuntimeError) as exc:
            raise SdkLinkerNameError("missing staged SDK runtime " + runtime) from exc
        if real.parent != lib or not real.is_file() or directory + real.name not in staged:
            raise SdkLinkerNameError("invalid staged SDK runtime " + runtime)
        if key in staged or alias.is_symlink() or alias.exists():
            # Existing owned links may point straight at the same versioned
            # file. Preserve them rather than overwriting.
            try:
                existing = alias.is_symlink() and not Path(os.readlink(alias)).is_absolute() and (
                    staged.get(key) == {"link": os.readlink(alias)} and alias.resolve(strict=True) == real)
            except (OSError, RuntimeError):
                existing = False
            if not existing:
                raise SdkLinkerNameError("conflicting SDK linker name " + key)
        else:
            planned[key] = {"link": soname}
    # Validate the entire plan before writing any links.
    for key, record in planned.items():
        (tree / key).symlink_to(record["link"])
    return planned


def namespace_loader_link(staged, tree):
    """Expose the core ELF interpreter on hosts where /lib64 points to /usr/lib64."""
    tree = tree.resolve(strict=True)
    name = "ld-linux-x86-64.so.2"
    key = "sdk/usr/lib/" + name
    loader = tree / key
    if (key not in staged or not loader.is_file() or loader.resolve(strict=True) != loader or
            not os.access(loader, os.X_OK)):
        raise ValueError("missing staged x86-64 ELF interpreter")
    alias = "sdk/usr/lib64/" + name
    out = tree / alias
    if out.parent.is_symlink() or out.parent.resolve() != out.parent:
        raise ValueError("aliased SDK ELF interpreter directory")
    target = "../lib/" + name
    if alias in staged or out.is_symlink() or out.exists():
        if staged.get(alias) == {"link": target} and out.is_symlink() and os.readlink(out) == target:
            return {}
        raise ValueError("conflicting SDK ELF interpreter " + alias)
    out.parent.mkdir(exist_ok=True)
    out.symlink_to(target)
    return {alias: {"link": target}}


def host_glibc_links(staged, tree):
    """Expose just the non-libc part of the verified Linux runtime by relative symlinks."""
    tree = tree.resolve(strict=True)
    directory = "sdk/usr/lib/cx/host-glibc"
    aliases = {}
    for key in sorted(staged):
        if posixpath.dirname(key) != "sdk/usr/lib":
            continue
        name = posixpath.basename(key)
        if ".so" not in name or name.startswith(GLIBC_NAMES):
            continue
        alias = directory + "/" + name
        if alias in staged:
            raise ValueError("unexpected host runtime alias " + alias)
        parent = tree / directory
        parent.mkdir(parents=True, exist_ok=True)
        if parent.resolve(strict=True) != parent:
            raise ValueError("aliased runtime directory")
        actual = (tree / key).resolve(strict=True)
        if (actual.parent != tree / "sdk/usr/lib" or actual.name.startswith(GLIBC_NAMES)
                or not actual.is_file()):
            raise ValueError("runtime alias does not reference a private library")
        target = "../../" + name
        link = tree / alias
        link.symlink_to(target)
        aliases[alias] = {"link": target}
    return aliases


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


def pinned_index(root, digest, profile):
    manifest = root / "toolchain.json"
    if manifest.is_symlink() or not manifest.is_file() or manifest.stat().st_size > 64 << 20:
        raise ValueError("expected a regular toolchain.json")
    payload = manifest.read_bytes()
    if hashlib.sha256(payload).hexdigest() != digest:
        raise ValueError("unexpected " + profile + " SDK manifest digest")
    index = json.loads(payload)
    if (index["format"] != "cx-sdk/1" or index.get("profile", "full") != profile or
            not index.get("cxc") or index["platform"] not in ("windows-x64-gnu", "linux-x64")):
        raise ValueError(f"expected a {profile} CXC-enabled SDK")
    return index, len(payload)


class Core:
    def __init__(self, source, digest):
        self.root = source.resolve(strict=True)
        self.index, self.manifest_size = pinned_index(self.root, digest, "full")
        self.select(digest)

    def select(self, digest):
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
        compiler_manifest = self.checked_file(metadata)
        compiler = json.loads(compiler_manifest.read_bytes())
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
        # Validate both inventories, including the inputs used only by the
        # compiler bootstrap. Bind the child inventory to retained files.
        self.omitted = {prefix + k for k in files if k == native or k.startswith("lib/cxc-bootstrap/")}
        for rel, digest in files.items():
            full = prefix + valid(rel)
            if (not isinstance(digest, str) or not re.fullmatch("[a-f0-9]{64}", digest) or
                    self.all.get(full, {}).get("sha256") != digest or "link" in self.all[full] or
                    (rel in identity and self.index.get(identity[rel]) != digest) or
                    (full not in self.omitted and full not in self.selected) or full == metadata):
                raise ValueError("unverified CXC inventory entry " + rel)
        # Application distributions combine a platform base and a newly built
        # compiler. Resolve the component relative to its verified manifest's
        # actual provider, rather than assuming it lives in the platform base.
        cpp2 = CPP2["inspect"](compiler_manifest.parents[2], "windows" if self.win else "linux", compiler)
        for key, value in cpp2.items():
            if self.index.get(key) != value:
                raise ValueError("CXC Cpp2 identity differs from the full SDK: " + key)
        self.native = prefix + native
        self.metadata = metadata
        self.compiler = dict(compiler, profile="core", parentSha256=self.all[metadata]["sha256"],
                             files={key: digest for key, digest in files.items() if prefix + key not in self.omitted})
        names = {"libcxlibc.a", "libcxlibcpp.a", "libcxcabi.a", "libcxcrt.a", "libcxcunwind.a", "freestanding.hpp", "runtime.cppm",
                   "std.cppm", "std.hpp", "memory.hpp", "vector.hpp", "string.hpp", "print.hpp",
                   "decimal.hpp", "ranges.hpp", "thread.hpp", "mutex.hpp"}
        for module in ("async", "http", "json", "net", "process", "testing"):
            names.update({module + ".hpp", module + ".cppm"})
        # Each generation adds a group. A barrier also needs the earlier
        # condition-variable implementation. Validate both inventories.
        def require_group(label, group, required=False):
            headers = tuple("include/c++/17.0.0/" + path for path in group)
            if not required and not any(rel in files or prefix + rel in self.all for rel in headers):
                return False
            for rel in headers:
                if rel not in files or prefix + rel not in self.selected:
                    raise ValueError("incomplete CXC " + label + " profile: " + rel)
            return True

        coordination = require_group("coordination", ("cx/latch.hpp", "cx/barrier.hpp", "cxlib/latch", "cxlib/barrier"))
        require_group("condition-variable", ("cx/condition_state.hpp", "cx/condition_variable.hpp",
                                             "cxlib/condition_variable"), coordination)
        for header in ("memory", "vector", "string", "format", "print", "charconv", "thread", "mutex", "cstdlib"):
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

    def source_path(self, name):
        return self.root, self.root / name

    def checked_file(self, name):
        origin, path = self.source_path(name)
        if path.parent not in self.checked:
            if path.parent.resolve(strict=True) != path.parent:
                raise ValueError("aliased SDK directory " + name)
            self.checked.add(path.parent)
        entry = self.all[name]
        if "link" in entry:
            target = entry["link"]
            if (self.win or not path.is_symlink() or os.readlink(path) != target or
                    target.startswith("/") or not path.resolve(strict=True).is_relative_to(origin)):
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

    def package_sources(self, staged, tree):
        # Collect exactly the files covered by CX's source_digest. A package
        # published from a workspace must survive removal of its examples,
        # benchmarks, tests and neighbouring applications.
        home = "" if self.win else "sdk/usr/lib/cx/"
        index = home + "cx-index/index.json"
        if index not in staged:
            return {}
        if "link" in staged[index]:
            raise ValueError("symlinked built-in index")
        packages = json.loads((tree / index).read_bytes())["packages"]
        added = {}
        for package in packages.values():
            for release in package["versions"]:
                data = release["source"]
                project, path = valid(data["project"]), data["path"]
                if "/" in project:
                    raise ValueError("invalid project in built-in index")
                suffix = project + "/" + (valid(path) + "/" if path != "." else "")
                target = home + "cx-index/sources/" + suffix
                location = target if any(n.startswith(target) for n in staged) else home + "examples/" + suffix
                hashes = {}
                for name in self.all:
                    if not name.startswith(location):
                        continue
                    rel = valid(name[len(location):])
                    if not indexed_source(rel):
                        continue
                    item = self.all[name]
                    if "link" in item:
                        raise ValueError("nonregular package input " + name)
                    hashes[rel] = item["sha256"]
                    if location == target:
                        continue
                    key = target + rel
                    if key in staged:
                        raise ValueError("inconsistent bundled package " + key)
                    if key in added:
                        if added[key] != item:
                            raise ValueError("conflicting bundled source " + key)
                        continue
                    src = self.checked_file(name)
                    dest = tree / key
                    dest.parent.mkdir(parents=True, exist_ok=True)
                    with src.open("rb") as stream, dest.open("xb") as f:
                        shutil.copyfileobj(stream, f)
                    if sha(dest) != item["sha256"]:
                        raise ValueError("changed bundled source " + key)
                    dest.chmod(0o755 if item["executable"] else 0o644)
                    added[key] = item
                digest = hashlib.sha256(json.dumps(hashes, sort_keys=True, separators=(",", ":"),
                                                    ensure_ascii=False).encode()).hexdigest()
                if not any(k.startswith("src/") for k in hashes) or digest != data["sha256"]:
                    raise ValueError("missing or stale bundled source " + suffix)
        return added

    def stage(self, tree):
        tree.mkdir()
        self.checked.clear()
        self.pending = deque(self.selected)
        for name in sorted(self.omitted):
            self.checked_file(name)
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
        if self.omitted.intersection(self.selected) or any(
                is_development_file(n) for n in self.selected):
            raise ValueError("a retained component depends on a compiler development file")
        # Only the staged inventory changes. Preserve full sizes and hashes
        # for the parent report, including the original nested descriptor.
        staged = {n: self.all[n] for n in self.selected}
        additions = self.package_sources(staged, tree)
        staged.update(additions)
        if not self.win:
            staged.update(namespace_loader_link(staged, tree))
            staged.update(native_linker_names(staged, tree))
            staged.update(host_glibc_links(staged, tree))
        inner = tree / self.metadata
        inner.write_text(json.dumps(self.compiler, indent=2, sort_keys=True) + "\n",
                         encoding="utf-8", newline="\n")
        staged[self.metadata] = dict(self.all[self.metadata], size=inner.stat().st_size, sha256=sha(inner))
        manifest = dict(self.index, profile="core", parentSha256=self.pin, compiler="", clang="",
                        files=staged)
        manifest.pop("astGrep", None)
        manifest.pop("selfHost", None)
        # Keep the provenance of the unmodified CX driver and CXC binaries.
        # The full provider list identifies source packages, not a promise
        # that every external tool in them is available.
        manifest["tools"] = ["cx", "cxc", "cppfront", "git", "curl", "ar", "ld"]
        index = tree / "toolchain.json"
        index.write_text(json.dumps(manifest, sort_keys=True, separators=(",", ":")) + "\n",
                         encoding="utf-8", newline="\n")
        totals = Counter()
        for name, group in self.selected.items():
            totals[group] += staged[name].get("size", 0)
        if additions:
            totals["packages"] += sum(v["size"] for v in additions.values())
        report = {"schema": "cx.core/1", "platform": self.index["platform"],
                  "developmentBytesRemoved": sum(v.get("size", 0) for n, v in self.all.items()
                                                 if is_development_file(n)),
                  "fullSha256": self.pin, "manifestSha256": sha(index), "files": len(staged),
                  "unpackedBytes": sum(totals.values()) + index.stat().st_size,
                  "fullBytes": sum(v.get("size", 0) for v in self.all.values()) + self.manifest_size,
                  "groups": dict(totals),
                  "nativeBackend": {"entry": "cxc --backend=native", "omitted": self.native,
                                    "omittedBytes": self.all[self.native]["size"],
                                    "inventorySha256": staged[self.metadata]["sha256"],
                                    "parentInventorySha256": self.compiler["parentSha256"]}}
        if report["unpackedBytes"] >= report["fullBytes"]:
            raise ValueError("core profile did not remove optional components")
        return report


def archive(tree, output):
    """One self-contained cx/ directory. Only the release builder needs Python."""
    import lzma
    import tarfile

    # Solid compression lets cc1 and cc1plus share a dictionary. BCJ only
    # transforms the byte stream, never the installed executables.
    filters = [{"id": lzma.FILTER_X86}, {"id": lzma.FILTER_LZMA2, "dict_size": 64 << 20,
                                          "nice_len": 72}]
    with lzma.open(output, "xb", filters=filters) as dest, tarfile.open(
            mode="w|", fileobj=dest, format=tarfile.GNU_FORMAT, bufsize=1 << 20) as tar:
        for path in sorted(tree.rglob("*"), key=lambda p: p.relative_to(tree).as_posix()):
            key = valid(path.relative_to(tree).as_posix())
            if not path.is_symlink() and path.is_dir():
                continue
            item = tar.gettarinfo(str(path), arcname="cx/" + key)
            item.uid = item.gid = item.mtime = 0
            item.uname = item.gname = ""
            if item.issym():
                if not path.resolve(strict=True).is_relative_to(tree):
                    raise ValueError("escaping release link " + key)
                item.mode = 0o777
                tar.addfile(item)
            elif item.isfile():
                item.mode = 0o755 if item.mode & 0o111 else 0o644
                with path.open("rb") as content:
                    tar.addfile(item, content)
            else:
                raise ValueError("invalid release entry " + key)


def publish(source, pin, out, *, stage_only=False):
    """Derive the application distribution from verified build inputs."""
    return publish_plan(Core(source, pin), out, stage_only=stage_only)


def publish_plan(core, out, *, stage_only=False):
    if out.resolve().is_relative_to(core.root):
        raise ValueError("choose an output directory outside the build tree")
    out.mkdir(parents=True, exist_ok=True)
    name = "cx-windows-x64" if core.win else "cx-linux-x64"
    with tempfile.TemporaryDirectory(dir=out.parent) as scratch:
        tree = Path(scratch) / "cx"
        result = core.stage(tree)
        pin_file = name + ".toolchain.sha256"
        report = name + ".json"
        files = [pin_file, report, "cx" if stage_only else name + ".tar.xz"]
        if any((out / f).exists() or (out / f).is_symlink() for f in files):
            raise ValueError("release output already exists")
        if not stage_only:
            path = tree.parent / files[-1]
            archive(tree, path)
            result.update(file=path.name, archiveSha256=sha(path), bytes=path.stat().st_size)
        (tree.parent / pin_file).write_text(result["manifestSha256"] + "  cx/toolchain.json\n",
                                            encoding="utf-8", newline="\n")
        (tree.parent / report).write_text(json.dumps(result, sort_keys=True, indent=2) + "\n",
                                          encoding="utf-8", newline="\n")
        for filename in files:
            (tree.parent / filename).rename(out / filename)
    return result


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("source", type=Path, help="maintainer staging tree with toolchain.json")
    p.add_argument("--sha256", required=True, help="trusted SHA-256 of toolchain.json")
    p.add_argument("--out", type=Path, required=True, help="new output directory")
    p.add_argument("--stage-only", action="store_true")
    args = p.parse_args()
    out = args.out.resolve()
    if out.exists() or args.out.is_symlink():
        raise ValueError("choose a fresh output directory")
    out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=out.parent) as scratch:
        pending = Path(scratch) / "product"
        result = publish(args.source, args.sha256, pending, stage_only=args.stage_only)
        pending.rename(out)
    print(json.dumps(result, sort_keys=True))


if __name__ == "__main__":
    main()
