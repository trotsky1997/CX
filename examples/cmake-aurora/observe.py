"""Exercise just the adjacent CMake fixture in a new directory."""

import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


def run(*args, cwd):
    p = subprocess.run(args, cwd=cwd, text=True, capture_output=True)
    if p.returncode:
        raise RuntimeError(f"{args!r}\n{p.stdout}{p.stderr}")
    return p.stdout


def observe(root):
    source = root / "source"
    source.mkdir()
    origin = Path(__file__).resolve().parent
    for name in ("CMakeLists.txt", "CMakePresets.json"):
        shutil.copyfile(origin / name, source / name)
    for name in ("src", "include", "tests"):
        shutil.copytree(origin / name, source / name)
    results = {}
    for preset in ("dev", "prod"):
        build = root / "out" / preset
        q = build / ".cmake/api/v1/query/client-cx"
        q.mkdir(parents=True)
        reqs = [
            {"kind": kind, "version": version}
            for kind, version in (("codemodel", 2), ("cache", 2), ("cmakeFiles", 1), ("toolchains", 1))
        ]
        (q / "query.json").write_text(json.dumps({"requests": reqs}))
        run("cmake", "--preset", preset, cwd=source)
        run("cmake", "--build", build, cwd=source)
        manifest = run("ctest", "--test-dir", build, "--show-only=json-v1", cwd=source)
        (build / "ctest.json").write_text(manifest)
        tests = json.loads(manifest)["tests"]
        assert [t["name"] for t in tests] == ["edge.alpha"]
        props = {p["name"]: p["value"] for p in tests[0]["properties"]}
        assert props["TIMEOUT"] == 10 and props["LABELS"] == ["image"]
        run("ctest", "--test-dir", build, "--no-tests=error", "--output-on-failure", cwd=source)
        run("cmake", "--install", build, "--prefix", build / "stage", cwd=source)
        assert run(build / "thumb", cwd=root).strip() == "128"
        assert run(build / "stage/bin/thumb", cwd=root).strip() == "128"
        reply = build / ".cmake/api/v1/reply"

        def read(name):
            return json.loads((reply / name).read_text())

        idx = read(max(reply.glob("index-*.json")).name)
        cm = read(next(o["jsonFile"] for o in idx["objects"] if o["kind"] == "codemodel"))
        (config,) = cm["configurations"]
        assert config["name"] == ("Debug" if preset == "dev" else "Release")
        found = {}
        for ref in config["targets"]:
            name = ref["name"]
            if name not in ("aurora_image", "image_test", "thumb"):
                continue
            target = read(ref["jsonFile"])
            (group,) = target["compileGroups"]
            macros = [d["define"] for d in group.get("defines", [])]
            assert ("AURORA_CHECKS=1" in macros) == (name == "aurora_image" and preset == "dev")
            assert any(Path(i["path"]).resolve() == source / "include" for i in group["includes"])
            assert group["languageStandard"]["standard"] == "23"
            found[name] = {
                "defines": macros,
                "flags": [f["fragment"] for f in group["compileCommandFragments"]],
            }
        assert len(found) == 3
        results[preset] = {
            "config": config["name"],
            "targets": found,
            "test": "edge.alpha",
            "output": 128,
            "installedOutput": 128,
        }
    print(json.dumps(results, indent=2))


if __name__ == "__main__":
    if len(sys.argv) == 1:
        with tempfile.TemporaryDirectory(prefix="cx-cmake-") as temp:
            observe(Path(temp).resolve())
    elif len(sys.argv) == 2:
        dest = Path(sys.argv[1]).resolve()
        dest.mkdir()
        observe(dest)
    else:
        raise SystemExit("usage: python3 observe.py [new-directory]")
