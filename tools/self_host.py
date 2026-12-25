#!/usr/bin/env python3
"""Build CX and optionally CXC from their CX workspaces, then reproduce both with stage 1."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import runpy
import subprocess
import sys
import tomllib

SOURCE = Path(__file__).resolve().parents[1]
release_ignore = runpy.run_path(str(Path(__file__).with_name("release_inputs.py")))["ignore_patterns"]
WIN = os.name == "nt"
EXE = ".exe" if WIN else ""
CX = "cx" + EXE


def sha(file):
    return hashlib.sha256(file.read_bytes()).hexdigest()


def copy_inputs(dest, groups):
    for name in groups:
        source = SOURCE / name
        output = dest / name
        if source.is_file():
            output.parent.mkdir(exist_ok=True, parents=True)
            shutil.copyfile(source, output)
        else:
            shutil.copytree(
                source,
                output,
                ignore=release_ignore(
                    ".cx", "cx.lock", "__pycache__", ".cx-index.lock", "*.pyc", ".git"
                ),
            )


PROFILE = ["-std=c++29", "-fmodules", "-freflection", "-fcontracts",
           "-fcontract-evaluation-semantic=enforce", "-fpattern-matching"]
LIBRARIES = {"cxabi": "libcxabi.a", "cxrt": "libcxrt.a"}
TOOLS = {"cx": "cx", "worker": "cx-clang-worker", "launcher": "cx-launcher", **LIBRARIES}
CXC = "cxc" + EXE


verification = runpy.run_path(str(SOURCE / "tools/verify_host.py"))
fingerprint = verification["source_fingerprint"]


def check(value, message):
    if not value:
        raise RuntimeError(message)


def stage(cx, cxc, work, dest, options, locked):
    dest.mkdir()
    copy_inputs(dest, ["support", "schema", "cx-index", "examples", "third_party/licenses",
                       "third_party/include/nlohmann/json.hpp"])
    (dest / "bin").mkdir()
    producer, driver = sha(cx), sha(cxc)
    env = dict(os.environ, CX_CXC=str(cxc))
    if not WIN:
        env["LD_LIBRARY_PATH"] = str(cxc.parents[1] / "lib64")
    print(f"{dest.name} building CX with {cx} and {cxc}", flush=True)
    cmd = [cx, "build", "--release", "--offline", "--workspace", "--rebuild", "--compiler",
           "cxc", "--json", "-j", str(options.jobs)]
    if locked:
        cmd.append("--locked")
    result = subprocess.run(cmd, cwd=work, env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    check(sha(cx) == producer and sha(cxc) == driver, "a producer changed during the CX build")
    if result.returncode:
        raise RuntimeError(f"CX exited {result.returncode}\n" +
                           (result.stderr[-3600:] + result.stdout[-5400:]).decode(errors="replace"))
    info = json.loads(result.stdout)
    cc = info["compiler"]
    check(cc["family"] == "cxc" and cc["engine"] == "gcc" and cc["driverSha256"] == driver,
          "wrong CXC compiler")
    check(info["compiled"] == len(info["units"]) and info["cached"] == 0,
          "a clean generation reused an object")
    check(set(info["outputs"]) == set(TOOLS), "unexpected workspace targets")
    ordered = [info["outputs"][key] for key in LIBRARIES]
    check([p for p in info["links"]["cx"] if p in ordered] == ordered, "CX runtime archive order")
    summary = {}
    for alias, artifact in TOOLS.items():
        with (work / "packages" / alias / "cx.toml").open("rb") as manifest:
            expected = tomllib.load(manifest)["native"]["sources"]
        units = [u for u in info["units"] if u["package"] == alias]
        check(sorted(u["label"] for u in units) == sorted(expected) and units, "wrong sources for " + alias)
        objects = {}
        for unit in units:
            args, source = unit["arguments"], unit["label"]
            check(not unit["cached"] and Path(args[0]).samefile(cxc)
                  and [f for f in args if f.startswith("-std=")] == [PROFILE[0]]
                  and all(f in args for f in PROFILE), "not a clean C++29 compilation of " + source)
            check(sha(work / source) == unit["sourceSha256"], "changed source " + source)
            objects[source] = dict(sha256=sha(Path(unit["object"])), sourceSha256=unit["sourceSha256"])
        tool = Path(info["links"][alias][0])
        output = Path(info["outputs"][alias])
        library = alias in LIBRARIES
        if library:
            check(tool.name in {"ar", "ar.exe", "llvm-ar", "llvm-ar.exe"} or
                  tool.name.endswith(("-ar", "-ar.exe")), "wrong runtime archiver")
        else:
            check(tool.samefile(cxc), "wrong link driver")
        expected_name = artifact if library else artifact + EXE
        check(output.resolve().is_relative_to(work.resolve()) and output.name == expected_name,
              "wrong product path for " + alias)
        # cxabi and cxrt are in the CLI. Only their proofs travel to stage 2.
        if not library:
            shutil.copy2(output, dest / "bin" / expected_name)
        summary[alias] = dict(sha256=sha(output), units=len(units), cached=0, compiler=cc,
                              producer=producer, objects=objects)
        print(f"{dest.name} {alias} {summary[alias]['sha256']}", flush=True)
    binary = dest / "bin" / CX
    subprocess.run([binary, "--version"], cwd=work, env=env, check=True)
    embedded = json.loads(subprocess.check_output([binary, "project", "schema"], cwd=work, env=env))
    check(embedded == json.loads((work / "schema/cx.schema.json").read_bytes()), "schema mismatch")
    shutil.copyfile(work / "cx.lock", dest / "cx.lock")
    return summary


def compiler_stage(source, cx, cxc, out, dest, options):
    print(f"{dest.name} building CXC", flush=True)
    subprocess.run([sys.executable, "-I", source / "sdk/bootstrap.py", "--single",
                    "--cx", cx, "--sdk", cxc.parents[1], "--out", out, "-j", str(options.jobs)],
                   cwd=source, check=True)
    record = json.loads((out / "bootstrap.json").read_bytes())
    check(record["schema"] == "cxc.bootstrap.v2" and len(record["stages"]) == 1, "wrong CXC report")
    evidence = record["stages"][0]
    check(evidence["cx"] == sha(cx) and evidence["producer"] == sha(cxc) and evidence["cached"] == 0
          and evidence["flags"] == PROFILE, "CXC was not built by the requested pair")
    sdk = out / "stage1"
    index = json.loads((sdk / "share/cxc/sdk.json").read_bytes())
    platform = "windows" if WIN else "linux"
    verification["verify_hosted"](sdk, index, platform, source)
    verification["verify_cpp2_receipt"](evidence.get("cpp2"), sdk, index, platform, evidence, source)
    (dest / "lib").mkdir()
    (out / "stage1").rename(dest / "lib/cxc")
    check(sha(dest / "lib/cxc/bin" / CXC) == evidence["products"][CXC], "CXC changed after build")
    evidence["compilerTree"] = verification["compiler_tree"](dest / "lib/cxc", platform)
    return evidence


def copy_compiler_sdk(cxc, target):
    subprocess.run([sys.executable, "-I", SOURCE / "tools/cxc_sdk.py",
                    cxc.parents[1], target / "lib/cxc", "windows" if WIN else "linux"], check=True)
    index = json.loads((target / "lib/cxc/share/cxc/sdk.json").read_bytes())
    verification["verify_cpp2_component"](target / "lib/cxc", index, "windows" if WIN else "linux")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", type=Path, default=SOURCE / "bin" / CX)
    parser.add_argument("--out", type=Path, required=True, help="new output directory")
    parser.add_argument("-j", "--jobs", type=int, default=4)
    parser.add_argument("--test", action="store_true", help="test stage 2 after comparing it")
    parser.add_argument("--compiler", choices=["cxc"], default="cxc")
    parser.add_argument("--cxc", type=Path, help="hosted CXC seed, defaults to the sibling SDK")
    parser.add_argument("--cxc-source", type=Path, help="CXC checkout for the joint release build")
    parser.add_argument("--windows-sdk", type=Path, help="UCRT64 root with host dependencies and LLVM 23")
    options = parser.parse_args()
    if not 1 <= options.jobs <= 256:
        parser.error("job count must be in the range 1..256")
    for key in ("CX_CXX", "CX_CXC", "CX_ARTIFACT_ROOT", "COMPILER_PATH", "GCC_EXEC_PREFIX",
                "CPATH", "C_INCLUDE_PATH", "CPLUS_INCLUDE_PATH", "LIBRARY_PATH", "DEPENDENCIES_OUTPUT"):
        os.environ.pop(key, None)
    os.environ.update(SOURCE_DATE_EPOCH="1797120000", TZ="UTC", PYTHONDONTWRITEBYTECODE="1",
                      PYTHONUTF8="1", NO_COLOR="1")
    if options.windows_sdk:
        if not WIN:
            parser.error("--windows-sdk needs a Windows host")
        prefix = options.windows_sdk.resolve(strict=True)
        os.environ["PATH"] = str(prefix / "bin") + os.pathsep + os.environ["PATH"]
        os.environ["CPLUS_INCLUDE_PATH"] = str(prefix / "include")
        os.environ["LIBRARY_PATH"] = str(prefix / "lib")
    cx = options.cx.resolve(strict=True)
    cxc = (options.cxc or cx.parents[1] / "lib/cxc/bin" / CXC).resolve(strict=True)
    source = options.cxc_source.resolve(strict=True) if options.cxc_source else None
    dest = options.out.resolve()
    if dest.exists() or dest.is_relative_to(cxc.parents[1]):
        parser.error("choose a new destination outside the seed")
    # Keep a failed build for inspection. Only the verified stage is promoted.
    sdk = cxc.parents[1]
    index = json.loads((sdk / "share/cxc/sdk.json").read_bytes())
    platform = "windows" if WIN else "linux"
    if source:
        # Reject a stale compiler before building the entire first CX generation.
        validate = runpy.run_path(str(SOURCE / "tools/verify_host.py"))["verify_hosted"]
        validate(sdk, index, platform, source, allow_missing_cpp2=True)
    else:
        verification["verify_cpp2_component"](sdk, index, platform)
    scratch = dest.with_name(dest.name + ".build")
    scratch.mkdir(parents=True)
    report = dict(format="cx-self-host/2", host=sys.platform, seed=sha(cx), cxcSeed=sha(cxc),
                  cpp=29, flags=PROFILE, sourceSha256=fingerprint(SOURCE, "cx"),
                  cxc={}, identical={}, tested=False)

    def save():
        (scratch / "self-host.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    save()
    previous_lock = None
    for number in (1, 2):
        label = "stage" + str(number)
        work = scratch / ("source" + str(number))
        work.mkdir()
        copy_inputs(work, ["cx.toml", "packages", "src", "schema", "support", "third_party"])
        check(fingerprint(work, "cx") == report["sourceSha256"], "CX inputs changed before compilation")
        target = scratch / label
        # A rebuilt CXC has a new identity; re-solve locally for that identity.
        # With a fixed CXC the previous lock must apply unmodified.
        if previous_lock and not source:
            shutil.copyfile(previous_lock, work / "cx.lock")
        report[label] = stage(cx, cxc, work, target, options, number == 2 and not source)
        check(fingerprint(work, "cx") == report["sourceSha256"], "CX inputs changed during compilation")
        previous_lock = target / "cx.lock"
        report["lockSha256"] = sha(previous_lock)
        save()
        if source:
            proof = compiler_stage(source, cx, cxc, scratch / ("cxc" + str(number)), target, options)
            report["cxc"][label] = proof
            cxc = target / "lib/cxc/bin" / CXC
            save()
        cx = target / "bin" / CX

    for key in TOOLS:
        a, b = report["stage1"][key], report["stage2"][key]
        report["identical"][key] = a["sha256"] == b["sha256"] and a["objects"] == b["objects"]
        check(a["producer"] == report["seed"] and b["producer"] == report["stage1"]["cx"]["sha256"],
              "second generation did not run the rebuilt CX")
    if source:
        a, b = report["cxc"]["stage1"], report["cxc"]["stage2"]
        report["identical"]["cxc"] = (a["products"] == b["products"] and a["objects"] == b["objects"]
                                        and set(a["compilerLibraries"]) == {"libcxc", "cxclinker"}
                                        and a["compilerLibraries"] == b["compilerLibraries"]
                                        and a["sourceSha256"] == b["sourceSha256"]
                                        and a["hosted"] == b["hosted"]
                                        and a["compilerTree"] == b["compilerTree"])
        check(a["producer"] == report["cxcSeed"] and b["producer"] == a["products"][CXC]
              and b["cx"] == report["stage1"]["cx"]["sha256"], "wrong second-generation producers")
    save()
    check(all(report["identical"].values()), f"stage 1/2 comparison failed, see {scratch}")
    if not source:
        copy_compiler_sdk(cxc, target)
    if options.test:
        if source:
            subprocess.run([sys.executable, "-I", source / "sdk/tests/run.py", "--cxc", cxc,
                            "--jobs", str(options.jobs), "--opt=-O2", "--json", target / "cxc-tests.json"],
                           cwd=source, check=True)
        suite = "windows.py" if WIN else "e2e.py"
        subprocess.run([sys.executable, SOURCE / "tests" / suite, cx, scratch / "tests"], check=True)
        report["tested"] = True
        save()
    shutil.copyfile(scratch / "self-host.json", target / "self-host.json")
    if source:
        verify = runpy.run_path(str(SOURCE / "tools/verify_host.py"))["verify"]
        verify(target, "windows" if WIN else "linux", compiler_source=source)
    target.rename(dest)
    print(f"Both generations match. See {dest / 'self-host.json'}", flush=True)


if __name__ == "__main__":
    main()
