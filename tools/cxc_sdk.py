"""Stage a CXC SDK in a CX distribution, including offline bootstrap inputs."""
import hashlib
import json
import os
from pathlib import Path
import re
import runpy
import shutil
import stat
import tempfile

CPP2 = runpy.run_path(str(Path(__file__).with_name("cxc_cpp2.py")))


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream,"sha256").hexdigest()


def inspect(root, host, *, upgrading=False):
    root = root.resolve(strict=True)
    manifest = root / "share/cxc/sdk.json"
    if manifest.is_symlink() or not manifest.is_file() or manifest.resolve(strict=True) != manifest:
        raise ValueError("invalid CXC SDK inventory")
    doc = json.loads(manifest.read_bytes())
    windows = host == "windows"
    suffix = ".exe" if windows else ""
    triple = "x86_64-w64-mingw32" if windows else "x86_64-pc-linux-gnu"
    frontend = f"libexec/gcc/{triple}/17.0.0/cc1plus{suffix}"
    if (doc["schema"] != "cxc.sdk.v1" or doc["host"] != host or doc["triple"] != triple or
        doc["frontend"] != frontend or not isinstance(doc.get("files"), dict) or
        not re.fullmatch(r"[0-9]+\.[0-9]+\.[0-9]+",doc["version"])):
        raise ValueError("incompatible CXC SDK")
    required = ["bin/cxc"+suffix,"bin/cxc-native"+suffix,frontend,
                "share/cxc/gcc-source.json","lib/cxc-bootstrap/inputs.json"]
    # Prior releases pinned exactly these five compiler artifacts. They are
    # accepted only as an existing destination when upgrading from a fully
    # verified source. A partial runtime manifest must never be accepted.
    previous = upgrading and set(doc["files"]) == set(required)
    names = ("cxlibc", "cxlibcpp", "cxcabi", "cxcrt", "cxcunwind")
    runtime = [f"lib/gcc/{triple}/17.0.0/lib{name}.a" for name in names]
    threaded = ["include/c++/17.0.0/" + name for name in
                ("cx/thread.hpp", "cx/mutex.hpp", "cxlib/thread", "cxlib/mutex", "cxlib/cstdlib")]
    # A pinned host before the standalone wait API has none of these paths.
    wait = ["include/c++/17.0.0/" + name for name in
            ("cx/condition_state.hpp", "cx/condition_variable.hpp", "cxlib/condition_variable")]
    coordination = ["include/c++/17.0.0/" + name for name in
                    ("cx/latch.hpp", "cx/barrier.hpp", "cxlib/latch", "cxlib/barrier")]

    def installed(group):
        return any(p in doc["files"] or (root / p).exists() or (root / p).is_symlink() for p in group)

    if installed(coordination):
        wait += coordination
    if installed(wait):
        if previous:
            raise ValueError("partial CXC condition-variable profile in legacy destination")
        threaded += wait
    # A complete older destination may be replaced. Mixed profiles never
    # supply the new source or hide a missing archive from a current profile.
    if upgrading and not any(p in doc["files"] or (root / p).exists() for p in runtime + threaded):
        runtime = [f"lib/gcc/{triple}/17.0.0/lib{name}.a" for name in ("cxc-freestanding", "cxrt", "cxabi")]
    else:
        runtime += threaded
    runtime += ["include/c++/17.0.0/cx/" + name for name in ("freestanding.hpp", "runtime.cppm")]
    runtime += ["include/c++/17.0.0/cx/" + name + suffix
                 for name in ("async", "http", "json", "net", "process", "testing")
                 for suffix in (".hpp", ".cppm")]
    cxlib = ["include/c++/17.0.0/cx/" + name for name in
             ("std.cppm", "std.hpp", "memory.hpp", "vector.hpp", "string.hpp", "print.hpp")]
    cxlib += ["include/c++/17.0.0/cxlib/" + name for name in
              ("memory", "vector", "string", "format", "print")]
    # Permit replacing a complete old destination. Every new source and
    # any destination with part of the numeric layer needs all three files.
    numeric = ["include/c++/17.0.0/" + name for name in
               ("cx/decimal.hpp", "cx/ranges.hpp", "cxlib/charconv")]
    if not upgrading or any(p in doc["files"] or (root / p).exists() for p in numeric):
        cxlib += numeric
    # An older destination can be upgraded, but never accept part of a new profile.
    if not upgrading or any(p in doc["files"] or (root / p).exists() for p in cxlib):
        required += cxlib
    if not previous:
        required += runtime
    if not upgrading or (root / "share/cxc/library.json").exists():
        required.append("share/cxc/library.json")
    cpp2 = CPP2["required"](host)
    builtin = not upgrading or installed(cpp2)
    if builtin:
        required += sorted(cpp2)
    # Include every advertised file, even when it belongs to a newer SDK.
    # Never read an untrusted relative path before checking its spelling.
    for file in sorted(set(required).union(doc["files"])):
        rel = Path(file)
        path = root / rel
        if (file not in doc["files"] or not rel.parts or rel.anchor or ".." in rel.parts or
                any(c in file for c in "\\:\0\r\n") or rel.as_posix() != file or
                path.is_symlink() or not path.is_file() or path.resolve(strict=True) != path or
                digest(path) != doc["files"][file]):
            raise ValueError(f"CXC artifact has changed at {file}")
    component = CPP2["inspect"](root, host, doc) if builtin else {}
    return {"cxc":doc["version"], "cxcFrontendSha256":doc["files"][frontend],
            "cxcDriverSha256":doc["files"]["bin/cxc"+suffix],
            "cxcSourceSha256":doc["files"]["share/cxc/gcc-source.json"], **component}


def inventory(root, host):
    # Refuse links that would leave the SDK. Walk both sides to detect
    # stale headers, extra files, empty directories and changed link targets.
    files = {}
    def walk(parent):
        with os.scandir(parent) as entries:
            for entry in entries:
                path = Path(entry.path)
                relative = path.relative_to(root)
                details = entry.stat(follow_symlinks=False)
                mode = details.st_mode
                if stat.S_ISLNK(mode):
                    target = os.readlink(path)
                    if host == "windows" or os.path.isabs(target) or not path.resolve(strict=True).is_relative_to(root):
                        raise ValueError(f"unexpected CXC symlink {path}")
                    files[relative] = ("link", target)
                elif getattr(details, "st_file_attributes", 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT:
                    raise ValueError(f"unexpected CXC reparse point {path}")
                elif stat.S_ISDIR(mode):
                    files[relative] = ("directory", mode)
                    walk(path)
                elif stat.S_ISREG(mode):
                    files[relative] = ("file", mode, details.st_size)
                else:
                    raise ValueError(f"unexpected CXC file type {path}")
    walk(root)
    return files


def matches(source, dest, host, expected):
    if inventory(dest, host) != expected:
        return False
    # Don't infer equality from timestamps. A compiler rebuild or a local
    # edit to the standard library can preserve both size and mtime.
    for relative, kind in expected.items():
        if kind[0] != "file":
            continue
        with (source / relative).open("rb") as a, (dest / relative).open("rb") as b:
            while True:
                part = a.read(256 * 1024)
                if part != b.read(256 * 1024):
                    return False
                if not part:
                    break
    return True


def stage(source, dest, host, *, workstation=False):
    if not source:
        return inspect(dest,host) if dest.is_dir() else {}
    source = source.resolve(strict=True)
    if dest.is_symlink() or (dest.exists() and
            getattr(dest.stat(follow_symlinks=False), "st_file_attributes", 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT):
        raise ValueError("linked CXC destination")
    info = inspect(source,host)
    if dest.resolve() == source:
        return info
    if dest.resolve().is_relative_to(source) or source.is_relative_to(dest.resolve()):
        raise ValueError("CXC paths must be disjoint")
    expected = inventory(source, host)
    # The Linux driver invokes lto1 and lto-wrapper. lto-dump is a developer
    # inspection utility, shipped with standalone CXC. Preserve all bootstrap
    # and runtime inputs, and reject a filtered target referenced by a link.
    omit = set()
    dump = Path("bin/lto-dump")
    if workstation and host == "linux" and dump in expected:
        if expected[dump][0] != "file":
            raise ValueError("unexpected lto-dump file type")
        for rel, kind in expected.items():
            if kind[0] == "link" and (source / rel).resolve() == source / dump:
                raise ValueError("lto-dump is a compiler link target")
        omit.add(dump)
        del expected[dump]
    if dest.exists():
        existing = inspect(dest, host, upgrading=True)
        if existing == info and matches(source, dest, host, expected):
            return info
    dest.parent.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(dir=dest.parent) as work:
        pending = Path(work)/"cxc"
        saved = Path(work)/"previous"
        def ignore(directory, names):
            return [item for item in names if (Path(directory) / item).relative_to(source) in omit]

        shutil.copytree(source, pending, symlinks=True, ignore=ignore if omit else None)
        if inventory(pending, host) != expected or inspect(pending,host) != info:
            raise ValueError("compiler changed while packaging")
        if dest.exists():
            dest.rename(saved)
        try:
            pending.rename(dest)
        except BaseException:
            if saved.exists():
                saved.rename(dest)
            raise
    return info

if __name__=="__main__":
    import argparse
    cli=argparse.ArgumentParser(description=__doc__)
    cli.add_argument("source",type=Path)
    cli.add_argument("destination",type=Path)
    cli.add_argument("host",choices=["linux","windows"])
    options=cli.parse_args()
    info=stage(options.source,options.destination,options.host)
    print(json.dumps(info,sort_keys=True))
