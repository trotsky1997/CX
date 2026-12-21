#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Publish an already pinned local installer asset as a bounded host archive."""
import argparse
import gzip
import hashlib
import json
import os
from pathlib import Path
import re
import stat
import tarfile
import zipfile


def sha(path):
    result = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            result.update(chunk)
    return result.hexdigest()


def safe(name):
    if not re.fullmatch(r"[A-Za-z0-9_+.,@%=/~-]+", name) or name.startswith("/") or any(x in ("", ".", "..") for x in name.split("/")):
        raise ValueError("unsupported member name: " + repr(name))
    return name


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--asset", type=Path, required=True)
    parser.add_argument("--record-sha256", required=True)
    parser.add_argument("--archive-url", required=True, help="final HTTPS URL of the generated archive")
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    if args.out.exists() or args.out.is_symlink():
        parser.error("output must be a new directory")
    if not re.fullmatch(r"https://[A-Za-z0-9._~:/?&=+%!-]+", args.archive_url):
        parser.error("archive URL must be a whitespace-free HTTPS URL without credentials or fragments")
    root = args.asset.resolve(strict=True)
    if sha(root / "install.cx") != args.record_sha256:
        parser.error("asset record digest mismatch")
    record = {}
    for line in (root / "install.cx").read_text(encoding="utf-8").splitlines():
        key, value = line.split(" ")
        if key in record:
            raise ValueError("duplicate asset record field")
        record[key] = value
    if record.get("format") != "cx-install-asset/1" or record.get("host") not in ("linux-x64", "windows-x64-gnu"):
        parser.error("unsupported asset")
    if not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9.+_-]{0,100}", record.get("version", "")) or record.get("channel") not in ("stable", "preview"):
        parser.error("invalid asset release identity")
    for filename, key in (("files.tsv", "files_sha256"), ("links.tsv", "links_sha256"), ("paths.bin", "paths_sha256"), ("installer", "script_sha256")):
        if sha(root / filename) != record[key]:
            raise ValueError("asset metadata changed: " + filename)
    if sha(root / "sdk/toolchain.json") != record["sdk_sha256"]:
        raise ValueError("SDK identity changed")
    members = [(name, root / name, 0o644) for name in ("install.cx", "files.tsv", "links.tsv", "paths.bin", "installer")]
    expected = set()
    for line in (root / "files.tsv").read_text(encoding="utf-8").splitlines():
        digest, executable, name = line.split("\t")
        safe(name)
        if name in expected or executable not in ("0", "1"):
            raise ValueError("invalid file inventory")
        expected.add(name)
        path = root / "sdk" / name
        if path.is_symlink() or not path.is_file() or path.parent.resolve() != path.parent or sha(path) != digest:
            raise ValueError("SDK member changed: " + name)
        if record["host"] == "linux-x64" and bool(path.stat().st_mode & 0o111) != (executable == "1"):
            raise ValueError("SDK executable mode changed: " + name)
        members.append(("sdk/" + name, path, 0o755 if executable == "1" else 0o644))
    for line in (root / "links.tsv").read_text(encoding="utf-8").splitlines():
        name, target = line.split("\t")
        safe(name)
        if name in expected or not re.fullmatch(r"[A-Za-z0-9_+.,@%=/~-]+", target) or target.startswith("/"):
            raise ValueError("invalid link inventory")
        expected.add(name)
        path = root / "sdk" / name
        if not path.is_symlink() or os.readlink(path) != target or not path.resolve().is_relative_to(root / "sdk"):
            raise ValueError("SDK symlink changed: " + name)
    actual = {p.relative_to(root / "sdk").as_posix() for p in (root / "sdk").rglob("*") if p.is_symlink() or not p.is_dir()}
    if actual != expected:
        raise ValueError("SDK namespace changed")
    if (root / "paths.bin").read_bytes() != b"".join(n.encode("utf-8") + b"\0" for n in sorted(expected)):
        raise ValueError("SDK path inventory changed")
    total = sum(path.stat().st_size for _, path, _ in members)
    if total > 8 * 1024 ** 3 or len(members) > 100000 or any(path.stat().st_size > 1024 ** 3 for _, path, _ in members):
        raise ValueError("asset exceeds bootstrap limits")
    args.out.mkdir(parents=True)
    suffix = ".tar.gz" if record["host"] == "linux-x64" else ".zip"
    filename = "cx-" + record["version"] + "-" + record["host"] + suffix
    archive = args.out / filename
    if suffix == ".tar.gz":
        # No directories, symlinks, hard links, PAX extensions or devices. The
        # installer reconstructs verified internal links after regular extraction.
        with archive.open("wb") as raw, gzip.GzipFile(filename="", fileobj=raw, mode="wb", mtime=0) as compressed:
            with tarfile.open(fileobj=compressed, mode="w", format=tarfile.USTAR_FORMAT) as output:
                for name, path, mode in sorted(members):
                    entry = tarfile.TarInfo(name)
                    entry.size = path.stat().st_size
                    entry.mode = mode
                    with path.open("rb") as content:
                        output.addfile(entry, content)
    else:
        with zipfile.ZipFile(archive, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=6, allowZip64=True) as output:
            for name, path, mode in sorted(members):
                entry = zipfile.ZipInfo(name, date_time=(1980, 1, 1, 0, 0, 0))
                entry.create_system = 3
                entry.external_attr = (stat.S_IFREG | mode) << 16
                entry.compress_type = zipfile.ZIP_DEFLATED
                with path.open("rb") as source, output.open(entry, "w", force_zip64=True) as dest:
                    for chunk in iter(lambda: source.read(1024 * 1024), b""):
                        dest.write(chunk)
    release = {"format": "cx-install-release/1", "host": record["host"], "version": record["version"], "channel": record["channel"],
               "archive_format": "tar-gzip-regular/1" if suffix == ".tar.gz" else "zip-regular/1", "archive_url": args.archive_url,
               "archive_sha256": sha(archive), "archive_size": archive.stat().st_size,
               "expanded_size": total, "members": len(members), "record_sha256": args.record_sha256}
    if release["archive_size"] > 2 * 1024 ** 3:
        raise ValueError("archive exceeds bootstrap size limit")
    (args.out / "release.json").write_bytes((json.dumps(release, indent=2) + "\n").encode("utf-8"))
    (args.out / "release.cx").write_bytes("".join(key + " " + str(value) + "\n" for key, value in release.items()).encode("utf-8"))
    print(json.dumps({"format": "cx-install-release-result/1", "ok": True, "archive": str(archive.resolve()),
                      "releaseRecord": str((args.out / "release.cx").resolve()), "releaseSha256": sha(args.out / "release.cx"),
                      **{key: value for key, value in release.items() if key != "format"}}, sort_keys=True))


if __name__ == "__main__":
    main()
