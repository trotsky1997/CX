#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Create the portable cx-model C++23 header distribution, without the CX SDK."""
import argparse
from hashlib import sha256
import io
import json
from pathlib import Path
import zipfile

repo = Path(__file__).resolve().parents[1]
package = repo / "cx-index/sources/cx-model"
# Same reader and number representation as the cx.json module. Changing its
# revision requires rerunning both the compatibility and reflection suites.
json_sha256 = "95b7a2048d9605ed2a189e2745342bf8b15ab62911c825aaec4d1c32a2473f58"


def build(runtime):
    entries = json.loads((repo / "cx-index/index.json").read_bytes())
    pinned = entries["packages"]["cx-model"]["versions"][-1]
    version = pinned["version"]
    if f'version = "{version}"' not in (package / "cx.toml").read_text(encoding="utf-8"):
        raise ValueError("the version in the manifest does not match the index")
    from_package = {}
    for file in sorted(package.rglob("*")):
        name = file.relative_to(package).as_posix()
        if file.is_file() and (name in ("LICENSE", "cx.toml") or name.startswith("src/")):
            if file.is_symlink() or not file.resolve().is_relative_to(package.resolve()):
                raise ValueError(f"untrusted path {name}")
            from_package[name] = file.read_bytes()
    source = {name: sha256(b).hexdigest() for name, b in from_package.items()}
    identity = sha256(json.dumps(source, separators=(",", ":"), sort_keys=True).encode()).hexdigest()
    if identity != pinned["source"]["sha256"]:
        raise ValueError("the cx-model source does not match the index")
    if not runtime.is_file() or runtime.is_symlink() or sha256(runtime.read_bytes()).hexdigest() != json_sha256:
        raise ValueError("expected the locked cx/json.hpp from CXC")
    files = {"include/" + name[4:]: content for name, content in from_package.items()
             if name.startswith("src/cx/") and name.endswith((".hpp", ".inc"))}
    files.update({
        "LICENSE": from_package["LICENSE"],
        "include/cx/json.hpp": runtime.read_bytes(),
        "README.md": (repo / "docs/model.md").read_bytes(),
        "README.zh.md": (repo / "docs/model.zh.md").read_bytes(),
        "example.cpp": (repo / "examples/model-account/src/main.cpp").read_text(encoding="utf-8")
            .replace("import std;\nimport cx.model;", "#include <cx/model.hpp>\n#include <iostream>").encode(),
        "test.cpp": (repo / "tests/model.cpp").read_bytes(),
        "model-errors.schema.json": (repo / "schema/model-errors.schema.json").read_bytes(),
    })
    if b"#include <cx/model.hpp>" not in files["example.cpp"]:
        raise ValueError("the portable example must include the header API")
    checksums = {n: sha256(data).hexdigest() for n, data in sorted(files.items())}
    manifest = {"format": "cx.model-distribution/1", "version": version,
                "sourceSha256": identity, "files": checksums}
    files["manifest.json"] = (json.dumps(manifest, indent=2) + "\n").encode()
    buffer = io.BytesIO()
    with zipfile.ZipFile(buffer, "w") as z:
        for name, content in sorted(files.items()):
            info = zipfile.ZipInfo(f"cx-model-{version}/{name}", date_time=(1980, 1, 1, 0, 0, 0))
            info.create_system = 3
            info.external_attr = 0o100644 << 16
            z.writestr(info, content, compress_type=zipfile.ZIP_DEFLATED, compresslevel=9)
    return buffer.getvalue()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--json-header", type=Path, required=True,
                        help="CXC sdk/runtime/include/cx/json.hpp")
    parser.add_argument("--out", required=True, type=Path, help="new portable zip")
    args = parser.parse_args()
    if args.out.suffix != ".zip":
        parser.error("--out needs a .zip suffix")
    contents = build(args.json_header)
    args.out.parent.mkdir(exist_ok=True, parents=True)
    with args.out.open("xb") as stream:
        stream.write(contents)
    print(json.dumps({"file": args.out.name, "bytes": len(contents),
                      "sha256": sha256(contents).hexdigest()}))


if __name__ == "__main__":
    main()
