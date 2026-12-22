#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""One real offline C++29 Strict user project consuming Core/Model bridge through its exported module."""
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
    work = args.work or Path(tempfile.mkdtemp(prefix="cx-core-model-"))
    work.mkdir(parents=True, exist_ok=True)
    work = work.resolve()
    app = work / "app"
    shutil.copytree(ROOT / "examples/core-model", app)
    frontend = next((sdk / "libexec/gcc").glob("*/*/cc1plus*"))
    pins = {str(p): sha(p) for p in [cx, cxc, frontend, sdk / "share/cxc/sdk.json"]}
    index = ROOT / "cx-index/index.json"
    index_pin = sha(index)
    release = next(v for v in json.loads(index.read_bytes())["packages"]["cxcore-model"]["versions"]
                   if v["version"] == "0.2.0")
    material = ROOT / "cx-index/sources/cxcore-model-0-2-0"
    material_pins = {p.relative_to(material).as_posix(): sha(p)
                     for p in sorted(material.rglob("*")) if p.is_file()}
    assert set(material_pins) == {"LICENSE", "cx.toml", "src/cx.core.model.cppm",
                                  "src/cx/core/model.hpp"}
    material_id = hashlib.sha256(json.dumps(material_pins, sort_keys=True,
                                separators=(",", ":")).encode()).hexdigest()
    assert material_id == release["source"]["sha256"]
    assert sha(material / "src/cx/core/model.hpp") == sha(ROOT / "support/cx/core/model.hpp")
    assert release["dependencies"] == {"cxcore": {"name": "cxcore", "version": "0.6.0"},
                                       "cx-model": {"name": "cx-model", "version": "0.2.0"}}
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
    report = {"format": "cx.core-model-user-package/1", "ok": False, "platform": os.name,
              "work": str(work), "project": str(app), "toolPins": pins, "release": release,
              "index": str(index), "indexSha256": index_pin,
              "materialFiles": material_pins, "materialSourceSha256": material_id,
              "exampleSourceSha256": sha(app / "src/main.cpp"), "calls": []}
    for tail in [["add", "cxcore-model@0.2.0", "--index-dir", str(ROOT / "cx-index"), "--offline"],
                 ["lock", "--offline", "--index-dir", str(ROOT / "cx-index")],
                 ["build", "--locked", "--offline"], ["run", "--locked", "--offline"]]:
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
    assert release["source"]["sha256"] in encoded and "0.6.0" in encoded and "0.2.0" in encoded
    build = json.loads(report["calls"][2]["stdout"])
    report["actualUnits"] = build.get("units", [])
    required = {"-std=c++29", "-fmodules", "-freflection", "-fcontracts",
                "-fcontract-evaluation-semantic=enforce", "-fpattern-matching"}
    assert len(report["actualUnits"]) == 5 and build["compiled"] == 5 and build["cached"] == 0
    assert all(required.issubset(unit["arguments"]) for unit in report["actualUnits"])
    authored = [unit for unit in report["actualUnits"]
                if Path(unit["source"]).is_relative_to(app)]
    assert len(authored) == 4
    assert all("-fcx-safety=strict" in unit["arguments"] for unit in authored)
    assert json.loads(report["calls"][3]["stdout"])["exitCode"] == 0
    assert all(sha(Path(path)) == pin for path, pin in pins.items())
    assert sha(index) == index_pin
    assert sha(app / "src/main.cpp") == report["exampleSourceSha256"]
    assert {p.relative_to(material).as_posix(): sha(p)
            for p in sorted(material.rglob("*")) if p.is_file()} == material_pins
    report.update(ok=True, lockSha256=sha(app / "cx.lock"), toolAndIndexInputsUnchanged=True,
                  scope="One new offline C++29 Strict user project. Explicit descriptors, exported ADL Text/Path leaf validation, dump/schema, Unicode scalar length and redacted NUL error location/offset; no CX/CXC rebuild or package matrix.")
    args.out.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(json.dumps({"ok": True, "calls": len(report["calls"]), "report": str(args.out)}))

if __name__ == "__main__":
    main()
