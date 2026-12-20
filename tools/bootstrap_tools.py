"""Extract a hash-pinned CMake/Ninja pair into an isolated local directory."""

import argparse
import hashlib
import json
from pathlib import Path
import platform
import shutil
import stat
import tempfile
from urllib.request import urlopen
import zipfile

files = (
    (
        "cmake",
        "4.1.2",
        "7587a2b2ce48df1fd68a68657b6c5a711b467c346812e46dfb9cd996cd6e2352",
        "cmake/data/bin",
        ("cmake", "ctest", "cpack"),
    ),
    (
        "ninja",
        "1.13.0",
        "fb46acf6b93b8dd0322adc3a4945452a4e774b75b91293bafcc7b7f8e6517dfa",
        "ninja-1.13.0.data/scripts",
        ("ninja",),
    ),
)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("target", type=Path)
    options = parser.add_mutually_exclusive_group(required=True)
    options.add_argument("--wheelhouse", type=Path)
    options.add_argument("--fetch", action="store_true")
    args = parser.parse_args()
    if (platform.system(), platform.machine()) != ("Linux", "x86_64"):
        parser.error("automatic bootstrap tools require Linux x86_64")
    target = args.target.resolve()
    target.mkdir(parents=True, exist_ok=True)
    paths = []
    for name, version, expected, directory, tools in files:
        wheel = f"{name}-{version}-py3-none-manylinux2014_x86_64.manylinux_2_17_x86_64.whl"
        blob = (args.wheelhouse or target) / wheel
        if not blob.is_file() and args.fetch:
            with urlopen(f"https://pypi.org/pypi/{name}/{version}/json", timeout=25) as metadata:
                url = next(
                    x["url"]
                    for x in json.load(metadata)["urls"]
                    if x["filename"] == wheel and x["digests"]["sha256"] == expected
                )
            if not url.startswith("https://files.pythonhosted.org/"):
                raise ValueError(f"unexpected source for {name}")
            with (
                urlopen(url, timeout=120) as response,
                tempfile.NamedTemporaryFile(dir=target, delete=False) as out,
            ):
                shutil.copyfileobj(response, out)
            new = Path(out.name)
            if hashlib.sha256(new.read_bytes()).hexdigest() != expected:
                new.unlink()
                raise ValueError(f"download digest mismatch for {name}")
            new.replace(blob)
        if hashlib.sha256(blob.read_bytes()).hexdigest() != expected:
            raise ValueError(f"invalid SHA-256 for {blob}")
        dest = target / expected
        if not dest.exists():
            with tempfile.TemporaryDirectory(dir=target, prefix="extract-") as scratch:
                stage = Path(scratch) / "files"
                with zipfile.ZipFile(blob) as archive:
                    archive.extractall(stage)
                for program in tools:
                    path = stage / directory / program
                    path.chmod(path.stat().st_mode | stat.S_IXUSR | stat.S_IXGRP | stat.S_IXOTH)
                stage.rename(dest)
        paths.append(str(dest / directory))
    print(":".join(paths))


if __name__ == "__main__":
    main()
