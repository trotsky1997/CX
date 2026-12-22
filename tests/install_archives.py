#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Offline negative tests of installer release records and archive preflight."""
import argparse
import gzip
import hashlib
import io
import json
import os
from pathlib import Path
import shutil
import stat
import subprocess
import tarfile
import tempfile
import zipfile


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--installer", type=Path, required=True)
    parser.add_argument("--runner", type=Path, required=True)
    parser.add_argument("--mode", choices=("sh", "powershell"), required=True)
    parser.add_argument("--work", type=Path)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    root = args.work.resolve() if args.work else Path(tempfile.mkdtemp(prefix="cx-install-archives-"))
    root.mkdir(parents=True, exist_ok=True)
    if any(root.iterdir()):
        parser.error("--work must be a new or empty directory")
    windows = args.mode == "powershell"

    def native(path):
        path = Path(path).resolve()
        if windows and os.name != "nt":
            return subprocess.check_output(["wslpath", "-w", str(path)], text=True).strip()
        return str(path)

    rows = []
    report = {"format": "cx.install-archive-negatives/1", "ok": False, "mode": args.mode,
              "installer": str(args.installer.resolve()), "installerSha256": sha(args.installer),
              "runner": str(args.runner.resolve()), "runnerSha256": sha(args.runner), "work": str(root), "responses": rows}

    def run(label, entries=None, changes=None, expected="integrity", message="", extra=None, index_extra="", bad_index_pin=False, corrupt_gzip=False):
        folder = root / label
        folder.mkdir()
        archive = folder / ("payload.zip" if windows else "payload.tar.gz")
        entries = entries if entries is not None else [("installer", b"fixture", "file")]
        if windows:
            with zipfile.ZipFile(archive, "w", compression=zipfile.ZIP_DEFLATED) as out:
                for name, content, kind in entries:
                    entry = zipfile.ZipInfo(name)
                    entry.create_system = 3
                    entry.external_attr = ((stat.S_IFREG if kind == "file" else stat.S_IFLNK if kind == "link" else stat.S_IFDIR) | 0o644) << 16
                    out.writestr(entry, content)
        else:
            with tarfile.open(archive, "w:gz", format=tarfile.USTAR_FORMAT) as out:
                for name, content, kind in entries:
                    entry = tarfile.TarInfo(name)
                    entry.mode = 0o644
                    if kind == "file":
                        entry.size = len(content)
                        out.addfile(entry, io.BytesIO(content))
                    else:
                        entry.type = tarfile.SYMTYPE if kind == "link" else tarfile.DIRTYPE if kind == "directory" else tarfile.LNKTYPE
                        entry.linkname = "../escape" if kind != "directory" else ""
                        out.addfile(entry)
        if corrupt_gzip:
            raw = bytearray(archive.read_bytes())
            raw[-8] ^= 1
            archive.write_bytes(raw)
        release = {"format": "cx-install-release/1", "host": "windows-x64-gnu" if windows else "linux-x64",
                   "version": "fixture-1", "channel": "preview", "archive_format": "zip-regular/1" if windows else "tar-gzip-regular/1",
                   "archive_url": "https://example.invalid/unreachable", "archive_sha256": sha(archive), "archive_size": archive.stat().st_size,
                   "expanded_size": sum(len(c) for _, c, k in entries if k == "file") or 1, "members": len(entries), "record_sha256": "0" * 64}
        release.update(changes or {})
        index = folder / "release.cx"
        index.write_bytes(("".join(key + " " + str(value) + "\n" for key, value in release.items()) + index_extra).encode())
        prefix = folder / "user prefix"
        (prefix / "state").mkdir(parents=True)
        (prefix / "state/owner").write_bytes(b"cx-user-install/1\n")
        (prefix / "state/active").write_bytes(b"a" * 64 + b"\n")
        marker = prefix / "user-marker.txt"
        marker.write_bytes(b"preserve\n")
        if windows:
            command = [str(args.runner), "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", native(args.installer),
                       "-Offline", "-Index", native(index), "-IndexSha256", "0" * 64 if bad_index_pin else sha(index), "-Archive", native(archive),
                       "-Channel", "preview", "-Prefix", native(prefix), "-NoModifyPath", "-Json"]
        else:
            command = [str(args.runner), str(args.installer.resolve()), "--offline", "--index", str(index), "--index-sha256", "0" * 64 if bad_index_pin else sha(index),
                       "--archive", str(archive), "--channel", "preview", "--prefix", str(prefix), "--no-modify-path", "--json"]
        command.extend(extra or [])
        proc = subprocess.run(command, capture_output=True, text=True, timeout=60, encoding="utf-8", errors="strict")
        response = json.loads(proc.stdout)
        row = {"label": label, "arguments": command, "exitCode": proc.returncode, "stdout": proc.stdout,
               "response": response, "stderr": proc.stderr}
        rows.append(row)
        assert proc.returncode and response["error"]["code"] == expected, row
        assert message in response["error"]["message"], row
        assert (prefix / "state/active").read_bytes() == b"a" * 64 + b"\n", label
        assert marker.read_bytes() == b"preserve\n", label
        assert not (folder / "escape").exists(), label
        assert not (prefix / "toolchains" / ("0" * 64)).exists(), label

    try:
        run("index-pin", bad_index_pin=True, message="index digest mismatch")
        run("archive-pin", changes={"archive_sha256": "1" * 64}, message="archive size or digest mismatch")
        run("archive-size", changes={"archive_size": 1}, message="archive size or digest mismatch")
        run("duplicate-field", index_extra="members 1\n", message="duplicate release record field")
        run("unknown-field", index_extra="unknown value\n", message="unknown")
        run("limit-archive", changes={"archive_size": 2147483649}, message="exceeds bootstrap limits")
        run("limit-expanded", changes={"expanded_size": 8589934593}, message="exceeds bootstrap limits")
        run("limit-members", changes={"members": 100001}, message="exceeds bootstrap limits")
        run("http-url", changes={"archive_url": "http://example.invalid/payload"}, message="must use HTTPS")
        run("wrong-platform", changes={"host": "unsupported"}, expected="unsupported-platform", message="release must provide")
        run("wrong-version", extra=["-Version" if windows else "--version", "missing"], expected="version", message="requested version")
        run("wrong-channel", changes={"channel": "stable"}, expected="channel", message="requested channel")
        run("traversal", entries=[("../escape", b"file", "file")], message="relative path" if windows else "member name")
        run("space", entries=[("sdk/space name", b"file", "file")], message="relative path" if windows else "member name")
        run("link", entries=[("sdk/link", b"file", "link")], message="regular files")
        run("directory", entries=[("sdk/", b"", "directory")], message="relative path" if windows else "regular files")
        run("duplicate-member", entries=[("installer", b"first", "file"), ("installer", b"second", "file")], message="colliding ZIP" if windows else "duplicate archive member")
        run("expanded-mismatch", changes={"expanded_size": 1}, message="expansion budget")
        run("member-mismatch", changes={"members": 2}, message="member count" if windows else "inventory does not match")
        if not windows:
            run("hardlink", entries=[("sdk/hardlink", b"", "hardlink")], message="regular files")
            run("gzip-output-limit", entries=[("sdk/large", b"x" * (2 * 1024 ** 2), "file")], changes={"expanded_size": 1}, message="expansion limit")
            run("gzip-crc", corrupt_gzip=True, message="gzip payload is invalid")
        report["ok"] = True
    finally:
        report["count"] = len(rows)
        args.out.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(json.dumps({"ok": True, "calls": len(rows), "out": str(args.out)}))


if __name__ == "__main__":
    main()
