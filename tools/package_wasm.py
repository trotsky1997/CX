#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Create a relocatable cx-target/1 pack from verified official archives.

The producer can run on a different host. Neither the files in the input
archives nor code in the target pack are executed at packaging time.
"""
import argparse
import hashlib
import json
from pathlib import Path, PurePosixPath
import shutil
import subprocess
import tarfile
import tempfile
import urllib.request
import zipfile

HERE = Path(__file__).resolve().parent
TARGETS = ["wasm32-wasi", "wasm32-wasip2", "wasm32-wasip3", "wasm32-unknown-unknown"]
PREVIEWS = ("wasm32-wasip1", "wasm32-wasip2", "wasm32-wasip3")
DLLS = {
    "lib/libedit.so.0.0.76": "lib/libedit.so.0",
    "lib/libclang-cpp.so.23.1-wasi-sdk": "lib/libclang-cpp.so.23.1-wasi-sdk",
    "lib/libLLVM.so.23.1-wasi-sdk": "lib/libLLVM.so.23.1-wasi-sdk",
}
TOOLS = {"clang++", "clang-scan-deps", "llvm-ar", "wasm-ld", "wasm-component-ld"}


def digest(p):
    h = hashlib.sha256()
    with p.open("rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            h.update(block)
    return h.hexdigest()


def write_json(p, doc):
    p.write_bytes((json.dumps(doc, sort_keys=True, indent=2) + "\n").encode())


def get(row, args):
    name = row["name"]
    if name != Path(name).name or ".." in name or not row["url"].startswith("https://"):
        raise ValueError("unsafe input descriptor " + name)
    p = args.cache / name
    if not p.exists():
        if not args.fetch:
            raise ValueError("missing " + name + ". Supply --fetch or a complete local cache")
        args.cache.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=args.cache) as tmp:
            incoming = Path(tmp) / "asset"
            with urllib.request.urlopen(row["url"], timeout=180) as stream, incoming.open("wb") as dst:
                remaining = row["size"]
                while data := stream.read(1 << 20):
                    remaining -= len(data)
                    if remaining < 0:
                        raise ValueError("oversized download " + name)
                    dst.write(data)
            if remaining or digest(incoming) != row["sha256"]:
                raise ValueError("digest mismatch downloading " + name)
            incoming.replace(p)
    if p.is_symlink() or not p.is_file() or p.stat().st_size != row["size"] or digest(p) != row["sha256"]:
        raise ValueError("untrusted input " + name)
    return p


def select(repository, member, windows):
    if "/" not in member or "\\" in member or ":" in member:
        return None
    key = member.split("/", 1)[1]
    if not key or key.startswith("/") or any(x in ("", ".", "..") for x in key.split("/")):
        return None
    if repository != "wasi-sdk":
        if key == repository + (".exe" if windows else ""):
            return "bin/" + key
        if "/" not in key and key.startswith(("LICENSE", "README", "NOTICE")):
            return "licenses/" + repository + "/" + key
        return None
    # Materialize the exact drivers, independent of archive alias semantics.
    if windows:
        if key in {"bin/" + n + ".exe" for n in TOOLS}:
            return key
    else:
        if key in DLLS:
            return DLLS[key]
        if key in {"bin/clang-23", "bin/lld"}:
            return {"bin/clang-23": "bin/clang++", "bin/lld": "bin/wasm-ld"}[key]
        if key in {"bin/clang-scan-deps", "bin/llvm-ar", "bin/wasm-component-ld"}:
            return key
    if key.startswith("lib/clang/23/include/"):
        return key
    if key.startswith("lib/clang/23/lib/wasm32-unknown-wasip") and "-threads" not in key:
        return key
    prefix = "share/wasi-sysroot/"
    if not key.startswith(prefix):
        return None
    path = key[len(prefix):]
    if "wasm32-webp2/" in path or "-threads/" in path or "/llvm-lto/" in path:
        return None
    if path.startswith(("include/", "share/libc++/")):
        return key
    if path.startswith(tuple("lib/" + x + "/" for x in PREVIEWS)) and not path.endswith(".so"):
        return key
    return None


def put(root, key, src):
    file = root / PurePosixPath(key)
    file.parent.mkdir(parents=True, exist_ok=True)
    with file.open("xb") as out:
        shutil.copyfileobj(src, out, 1 << 20)
    file.chmod(0o755 if key.startswith("bin/") else 0o644)


def unpack(root, row, archive, windows):
    def choose(name):
        return select(row["repository"], name, windows)

    if archive.suffix == ".zip":
        with zipfile.ZipFile(archive) as z:
            for info in z.infolist():
                key = choose(info.filename)
                if key and not info.is_dir():
                    with z.open(info) as src:
                        put(root, key, src)
    else:
        with tarfile.open(archive, "r|*") as t:
            for entry in t:
                if not entry.isfile():
                    continue
                key = choose(entry.name)
                if key:
                    with t.extractfile(entry) as src:
                        put(root, key, src)


def notice(root, row, p):
    members = row.get("members") or ([row["member"]] if "member" in row else [])
    if not members:
        with p.open("rb") as f:
            put(root, "licenses/" + row["name"], f)
        return
    with tarfile.open(p) as t:
        for name in members:
            with t.extractfile(name) as f:
                put(root, "licenses/" + name, f)


def package(root, args):
    windows = args.platform == "windows"
    exe = ".exe" if windows else ""
    sources = [e for e in json.loads((HERE / "wasm-inputs.json").read_bytes()) if e["platform"] == args.platform]
    licenses = [e for e in json.loads((HERE / "wasm-notices.json").read_bytes())
                if not windows or not e["name"].startswith("libedit-")]
    for row in licenses:
        notice(root, row, get(row, args))
    for row in sources:
        unpack(root, row, get(row, args), windows)
    write_json(root / "licenses" / "sources.json", {"tools": sources, "notices": licenses})
    for name in TOOLS | {"wasmtime", "wasm-tools"}:
        if not (root / "bin" / (name + exe)).is_file():
            raise ValueError("archive lacks " + name)
    for model in PREVIEWS:
        sysroot = root / "share/wasi-sysroot/lib" / model
        for item in ("libc.a", "crt1-command.o", "eh/libc++.a", "eh/libunwind.a", "noeh/libc++.a"):
            if not (sysroot / item).is_file():
                raise ValueError("missing " + model + "/" + item)
    files = {}
    for p in sorted(root.rglob("*")):
        if p.is_file():
            key = p.relative_to(root).as_posix()
            files[key] = {"sha256": digest(p), "size": p.stat().st_size,
                          "executable": key.startswith("bin/")}
    doc = {"format": "cx-target/1", "entry": "bin/clang++" + exe, "runner": "bin/wasmtime" + exe,
           "runnerVersion": "wasmtime 51.0.2", "validator": "wasm-tools 1.264.0",
           "target": TARGETS[0], "targets": TARGETS, "compiler": "clang 23.1.6", "sdk": "wasi-sdk-35",
           "platform": "windows-x64-gnu" if windows else "linux-x64", "files": files}
    write_json(root / "toolchain.json", doc)
    return {"platform": doc["platform"], "sha256": digest(root / "toolchain.json"),
            "files": len(files), "bytes": sum(e["size"] for e in files.values())}


def archive_pack(root, dest, platform):
    """Package the same staged bytes on every build machine."""
    windows = platform == "windows"
    stem = "cx-" + platform + "-x64-wasm32-target"
    suffix = ".zip" if windows else ".tar.zst"
    output = dest / (stem + suffix)
    manifest = dest / (stem + ".toolchain.sha256")
    checksum = dest / (stem + ".sha256")
    dest.mkdir(exist_ok=True, parents=True)
    if any(p.exists() or p.is_symlink() for p in (output, manifest, checksum)):
        raise ValueError("refusing to overwrite a target release in " + str(dest))
    with tempfile.TemporaryDirectory(dir=dest) as folder:
        stage = Path(folder) / output.name
        if windows:
            with zipfile.ZipFile(stage, "x", compression=zipfile.ZIP_DEFLATED) as z:
                for file in sorted(root.rglob("*")):
                    if not file.is_file():
                        continue
                    name = file.relative_to(root.parent).as_posix()
                    entry = zipfile.ZipInfo(name, date_time=(1980, 1, 1, 0, 0, 0))
                    entry.create_system = 3
                    entry.external_attr = (0o100755 if name.endswith(".exe") else 0o100644) << 16
                    entry.compress_type = zipfile.ZIP_DEFLATED
                    with z.open(entry, "w") as out, file.open("rb") as f:
                        shutil.copyfileobj(f, out, 1 << 20)
        else:
            with stage.open("xb") as f:
                with subprocess.Popen(["zstd", "-q", "-8", "-T2", "-c"], stdin=subprocess.PIPE, stdout=f) as proc:
                    with proc.stdin, tarfile.open(fileobj=proc.stdin, mode="w|", format=tarfile.GNU_FORMAT) as t:
                        for file in sorted(root.rglob("*")):
                            if not file.is_file():
                                continue
                            info = tarfile.TarInfo(file.relative_to(root.parent).as_posix())
                            info.size = file.stat().st_size
                            info.mode = 0o755 if file.parent == root / "bin" else 0o644
                            with file.open("rb") as stream:
                                t.addfile(info, stream)
                    if proc.wait():
                        raise ValueError("zstd compression failed")
        h = digest(stage)
        stage.rename(output)
    manifest.write_bytes((digest(root / "toolchain.json") + "  wasm32-wasi/toolchain.json\n").encode())
    checksum.write_bytes((h + "  " + output.name + "\n").encode())
    return {"name": output.name, "sha256": h, "bytes": output.stat().st_size}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--platform", choices=["linux", "windows"], required=True)
    parser.add_argument("--cache", type=Path, required=True, help="Directory with the pinned downloads")
    parser.add_argument("--fetch", action="store_true", help="Download missing inputs and check their digests")
    parser.add_argument("--out", type=Path, required=True, help="New directory for the target pack")
    parser.add_argument("--release", type=Path, help="Also emit a deterministic target archive and digest files")
    args = parser.parse_args()
    if args.out.exists() or args.out.is_symlink():
        parser.error("select a new output directory")
    args.out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=args.out.parent) as d:
        root = Path(d) / "wasm32-wasi"
        root.mkdir()
        result = package(root, args)
        if args.release:
            if args.release.resolve().is_relative_to(args.out.resolve()):
                parser.error("put the release archive outside the unpacked target pack")
            result["archive"] = archive_pack(root, args.release, args.platform)
        root.rename(args.out)
        print(json.dumps(result, sort_keys=True))


if __name__ == "__main__":
    main()
