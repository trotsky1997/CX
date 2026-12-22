#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""One offline Strict C++29 user project writing model UTF-8 through the FS/Core modules."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", required=True, type=Path)
    parser.add_argument("--cxc", required=True, type=Path)
    parser.add_argument("--work", type=Path)
    parser.add_argument("--out", required=True, type=Path)
    args = parser.parse_args()
    cx = args.cx.resolve(strict=True)
    cxc = args.cxc.resolve(strict=True)
    sdk = cxc.parent.parent
    work = args.work or Path(tempfile.mkdtemp(prefix="cx-core-write-package-"))
    work.mkdir(parents=True, exist_ok=True)
    work = work.resolve()
    app = work / "app"
    shutil.copytree(ROOT / "examples/core-write", app)
    frontend = next((sdk / "libexec/gcc").glob("*/*/cc1plus*"))
    pins = {str(p): sha(p) for p in [cx, cxc, frontend, sdk / "share/cxc/sdk.json"]}
    index = ROOT / "cx-index/index.json"
    index_pin = sha(index)
    release = next(v for v in json.loads(index.read_bytes())["packages"]["cxcore-fs"]["versions"]
                   if v["version"] == "0.3.0")
    material = ROOT / "cx-index/sources/cxcore-fs-0-3-0"
    material_pins = {p.relative_to(material).as_posix(): sha(p)
                     for p in sorted(material.rglob("*")) if p.is_file()}
    assert set(material_pins) == {"LICENSE", "cx.toml", "src/cx.fs.cppm",
                                  "src/cx/fs/file.hpp", "src/cx/fs/file_identity.ipp", "src/file_identity.cpp"}
    material_id = hashlib.sha256(json.dumps(material_pins, sort_keys=True,
                                separators=(",", ":")).encode()).hexdigest()
    assert material_id == release["source"]["sha256"]
    assert sha(material / "src/cx/fs/file.hpp") == sha(ROOT / "support/cx/fs/file.hpp")
    assert sha(material / "src/cx/fs/file_identity.ipp") == sha(ROOT / "support/cx/fs/file_identity.ipp")
    assert release["dependencies"] == {"cxcore": {"name": "cxcore", "version": "0.8.0"}}
    for name, pin in material_pins.items():
        if name != "cx.toml":
            assert sha(ROOT / "cx-index/sources/cxcore-fs-0-2-0" / name) == pin
    core_material = ROOT / "cx-index/sources/cxcore-0-8-0"
    core_files = {p.relative_to(core_material).as_posix(): sha(p)
                  for p in sorted(core_material.rglob("*")) if p.is_file()}
    core_release = next(v for v in json.loads(index.read_bytes())["packages"]["cxcore"]["versions"]
                        if v["version"] == "0.8.0")
    assert len(core_files) == 18
    assert hashlib.sha256(json.dumps(core_files, sort_keys=True,
                          separators=(",", ":")).encode()).hexdigest() == core_release["source"]["sha256"]
    assert sha(core_material / "src/cx/core/write.hpp") == sha(ROOT / "support/cx/core/write.hpp")
    companion = ROOT / "cx-index/sources/cxcore-model-0-4-0"
    companion_files = {p.relative_to(companion).as_posix(): sha(p)
                       for p in sorted(companion.rglob("*")) if p.is_file()}
    companion_release = next(v for v in json.loads(index.read_bytes())["packages"]["cxcore-model"]["versions"]
                             if v["version"] == "0.4.0")
    assert len(companion_files) == 4
    assert hashlib.sha256(json.dumps(companion_files, sort_keys=True,
                          separators=(",", ":")).encode()).hexdigest() == companion_release["source"]["sha256"]
    for name, pin in companion_files.items():
        if name != "cx.toml":
            assert sha(ROOT / "cx-index/sources/cxcore-model-0-3-0" / name) == pin
    env = {k: v for k, v in os.environ.items() if not k.startswith("CX_")}
    env.update(CX_CXC=str(cxc), CX_MODULE_CACHE=str(work / "modules"),
               CX_SDK_STORE=str(work / "sdk-store"), CX_TARGET_STORE=str(work / "targets"),
               HOME=str(work / "home"), XDG_CACHE_HOME=str(work / "home/.cache"),
               NO_COLOR="1", PYTHONDONTWRITEBYTECODE="1", PYTHONUTF8="1")
    (work / "home").mkdir()
    if os.name == "nt":
        env["USERPROFILE"] = str(work / "home")
        env["PATH"] = os.pathsep.join([str(cxc.parent), str(cx.parent),
                                      str(Path(os.environ.get("SystemRoot", "C:/Windows")) / "System32")])
    else:
        env["PATH"] = "/usr/bin:/bin"
        env["LD_LIBRARY_PATH"] = str(sdk / "lib64")
    report = {"format": "cx.core-write-user-package/1", "ok": False, "platform": os.name,
              "work": str(work), "project": str(app), "toolPins": pins, "release": release,
              "index": str(index), "indexSha256": index_pin,
              "materialFiles": material_pins, "materialSourceSha256": material_id,
              "coreRelease": core_release, "coreMaterialFiles": core_files,
              "companionRelease": companion_release, "companionMaterialFiles": companion_files,
              "exampleSourceSha256": sha(app / "src/main.cpp"), "calls": []}
    for tail in [["add", "cxcore-fs@0.3.0", "--index-dir", str(ROOT / "cx-index"), "--offline"],
                 ["lock", "--offline", "--index-dir", str(ROOT / "cx-index")],
                 ["build", "--locked", "--offline"], ["run", "--locked", "--offline"]]:
        if tail[0] == "run":
            primary = app / ".cx/core-write-小满.bin"
            alias = app / ".cx/core-write-alias.bin"
            assert primary.parent.is_dir() and not primary.exists() and not alias.exists()
            with primary.open("xb") as stream:
                stream.write(b"owned fixture before explicit truncate")
            os.link(primary, alias)
            assert os.path.samefile(primary, alias)
            report["aliasFixture"] = {"primary": str(primary), "alias": str(alias),
                                       "sameFileBeforeRun": True, "createdOnlyInOwnedProject": True}
        argv = [str(cx), *tail, "--json"]
        result = subprocess.run(argv, cwd=app, env=env, capture_output=True,
                                text=True, encoding="utf-8", timeout=240)
        report["calls"].append({"argv": argv, "cwd": str(app), "exit": result.returncode,
                                "stdout": result.stdout, "stderr": result.stderr})
        args.out.parent.mkdir(parents=True, exist_ok=True)
        args.out.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
        print(tail[0], result.returncode, flush=True)
        if result.returncode:
            raise RuntimeError(result.stderr + "\n" + result.stdout)
    lock = json.loads((app / "cx.lock").read_bytes())
    encoded = json.dumps(lock)
    assert release["source"]["sha256"] in encoded and "0.8.0" in encoded and "0.4.0" in encoded
    assert companion_release["source"]["sha256"] in encoded
    assert core_release["source"]["sha256"] in encoded
    build = json.loads(report["calls"][2]["stdout"])
    report["actualUnits"] = build.get("units", [])
    required = {"-std=c++29", "-fmodules", "-freflection", "-fcontracts",
                "-fcontract-evaluation-semantic=enforce", "-fpattern-matching"}
    assert len(report["actualUnits"]) == 7 and build["compiled"] == 7 and build["cached"] == 0
    assert all(required.issubset(unit["arguments"]) for unit in report["actualUnits"])
    authored = [unit for unit in report["actualUnits"]
                if Path(unit["source"]).is_relative_to(app)]
    assert len(authored) == 6
    assert all("-fcx-safety=strict" in unit["arguments"] for unit in authored)
    assert json.loads(report["calls"][3]["stdout"])["exitCode"] == 0
    expected_bytes = b"A\0" + "小满🚀".encode("utf-8")
    file = app / ".cx/core-write-小满.bin"
    assert file.read_bytes() == expected_bytes
    alias = app / ".cx/core-write-alias.bin"
    other = app / ".cx/core-write-other.bin"
    assert alias.read_bytes() == expected_bytes and other.read_bytes() == b""
    assert os.path.samefile(file, alias) and not os.path.samefile(file, other)
    core = [node for request in lock["requests"].values() for node in request["packages"].values()
            if node["config"]["name"] == "cxcore"]
    assert len(core) == 1 and core[0]["config"]["version"] == "0.8.0"
    report["writtenFile"] = {"path": str(file), "sha256": sha(file), "bytes": len(expected_bytes)}
    report["aliasAfterRun"] = {"sameFile": True, "sameBytes": True,
                                "otherFileDistinct": True, "otherBytes": 0}
    assert all(sha(Path(path)) == pin for path, pin in pins.items())
    assert sha(index) == index_pin
    assert sha(app / "src/main.cpp") == report["exampleSourceSha256"]
    assert {p.relative_to(material).as_posix(): sha(p)
            for p in sorted(material.rglob("*")) if p.is_file()} == material_pins
    assert {p.relative_to(companion).as_posix(): sha(p)
            for p in sorted(companion.rglob("*")) if p.is_file()} == companion_files
    report.update(ok=True, lockSha256=sha(app / "cx.lock"), toolAndIndexInputsUnchanged=True,
                  scope="Four offline CX calls. Core0.8 FS0.3/Model0.4 modules; model-produced Unicode/NUL Text written using write_text, confirmed short-write failure, native alias identity, read_text/transfer, explicit flush/close, schema and field errors; no CX/CXC rebuild or package matrix.")
    args.out.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(json.dumps({"ok": True, "calls": len(report["calls"]), "report": str(args.out)}))

if __name__ == "__main__":
    main()
