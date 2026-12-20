# SPDX-License-Identifier: Apache-2.0
"""Build a pinned archive reader for the Linux SDK. No download at build or run time."""
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tarfile
import tempfile

VERSION = "3.8.11"
SHA256 = "a3dc0872b1b39da34dc18ef1b944f0f11ffd37425d70ae04be679279f1cf43d2"
URL = f"https://github.com/libarchive/libarchive/releases/download/v{VERSION}/libarchive-{VERSION}.tar.xz"
# CX reads tar and ZIP, including the four compressed tar families in source_archive.cpp.
# zlib and iconv are also needed to handle deflated ZIP entries and non-ASCII filenames.
ENABLED = ("ZLIB", "ZSTD", "LZMA", "BZip2", "ICONV")
DISABLED = ("LIBXML2", "BSDXML", "EXPAT", "XATTR", "ACL", "LZO", "LZ4", "LIBB2", "PCREPOSIX",
            "PCRE2POSIX", "TAR", "CPIO", "CAT", "UNZIP", "TEST", "COVERAGE")
SONAME = "libarchive.so.13"


def build(archive, output):
    archive = Path(archive)
    if archive.is_symlink() or not archive.is_file():
        raise ValueError(f"expected a local source archive from {URL}")
    options = [f"-DENABLE_{key}=ON" for key in ENABLED]
    options += [f"-DENABLE_{key}=OFF" for key in DISABLED]
    tool_env = dict(os.environ, LC_ALL="C", SOURCE_DATE_EPOCH="1704067200")
    output = Path(output)
    output.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output) as temp:
        root = Path(temp)
        with archive.open("rb") as f:
            if hashlib.file_digest(f, "sha256").hexdigest() != SHA256:
                raise ValueError("libarchive source hash mismatch")
            f.seek(0)
            with tarfile.open(mode="r:xz", fileobj=f) as tar:
                tar.extractall(root, filter="data")
        source = root / f"libarchive-{VERSION}"
        work = root / "build"
        config = ["cmake", "-S", str(source), "-B", str(work), "-G", "Ninja",
                  "-DCMAKE_BUILD_TYPE=MinSizeRel", "-DBUILD_SHARED_LIBS=ON",
                  "-DCMAKE_C_FLAGS=-fstack-protector-strong -D_FORTIFY_SOURCE=3 -ffunction-sections -fdata-sections",
                  "-DCMAKE_SHARED_LINKER_FLAGS=-Wl,--gc-sections,-z,relro,-z,now,-s", *options]
        for cmd in [config, ["cmake", "--build", str(work), "--target", "archive", "-j", "4"]]:
            r = subprocess.run(cmd, env=tool_env, capture_output=True, text=True, timeout=1200)
            if r.returncode:
                raise RuntimeError((r.stdout + r.stderr)[-2200:])
        product = work / "libarchive" / SONAME
        elf = subprocess.check_output(["readelf", "-dW", product], text=True, env=tool_env)
        needed = sorted(re.findall(r"\(NEEDED\).*?\[(.*?)\]", elf))
        for lib in ("libbz2.so.", "liblzma.so.", "libz.so.", "libzstd.so."):
            if not any(name.startswith(lib) for name in needed):
                raise ValueError("missing in-process decoder " + lib)
        if ("[" + SONAME + "]" not in elf or
                any(name.startswith(("libicu", "libxml", "libexpat")) for name in needed)):
            raise ValueError("unexpected libarchive dependencies")
        shutil.copy2(product, output / SONAME)
        shutil.copyfile(source / "COPYING", output / "COPYING")
        for name in ("archive.h", "archive_entry.h"):
            shutil.copyfile(source / "libarchive" / name, output / name)
    record = {"version": VERSION, "source": URL, "sourceSha256": SHA256,
              "recipe": "tools/archive_runtime.py", "options": options, "needed": needed,
              "librarySha256": hashlib.sha256((output / SONAME).read_bytes()).hexdigest()}
    (output / "archive.json").write_text(json.dumps(record, sort_keys=True, indent=2) + "\n")
    return record
