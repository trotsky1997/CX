#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exercise a Linux CX SDK and a separately installed Windows x64 target pack."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import tarfile
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]
TARGET, ALIAS, TRIPLE = "windows-x64-gnu", "x86_64-windows", "x86_64-w64-mingw32"


def require(ok, diagnostic):
    if not ok:
        raise RuntimeError(str(diagnostic)[:1200])


def pe(file):
    with file.open("rb") as f:
        require(f.read(2) == b"MZ", file)
        f.seek(60)
        f.seek(struct.unpack("<I", f.read(4))[0])
        require(f.read(6) == b"PE\0\0\x64\x86", file)


def suite(options, root):
    cx = options.cx.resolve(strict=True)
    pack = options.pack.resolve(strict=True)
    digest = options.sha256
    require(hashlib.sha256((pack / "toolchain.json").read_bytes()).hexdigest() == digest, pack)
    env = {k: v for k, v in os.environ.items()
           if k in ("WSL_INTEROP", "WSL_DISTRO_NAME", "CX_WINDOWS_RUNNER", "LANG", "LC_ALL")}
    if options.developer:
        for k in ("PATH", "LD_LIBRARY_PATH", "CX_CXC"):
            if k in os.environ:
                env[k] = os.environ[k]
    else:
        env["PATH"] = ""
    store = root / "targets"
    env.update(CX_TARGET_STORE=str(store), CX_SDK_STORE=str(root / "tools"), NO_COLOR="1",
               HOME=str(root), TMPDIR=str(root))
    app = root / "space in path"
    app.mkdir()
    records = []
    validator = None
    if options.validate:
        from jsonschema import Draft202012Validator
        validator = Draft202012Validator(json.loads((ROOT / "schema/automation.schema.json").read_bytes()))

    def write(name, body, cwd=app):
        f = cwd / name
        f.parent.mkdir(parents=True, exist_ok=True)
        f.write_text(body, encoding="utf-8")

    def call(*args, cwd=app, error=None, offline_runner=False):
        t = time.monotonic()
        settings = dict(env, CX_WINDOWS_RUNNER="none") if offline_runner else env
        p = subprocess.run([cx, "--json", *args], cwd=cwd, env=settings, capture_output=True,
                           input=b"", timeout=420)
        try:
            data = json.loads(p.stdout)
        except ValueError as exc:
            raise RuntimeError((args, p.returncode, p.stdout[:320], p.stderr[-700:])) from exc
        if error:
            require(p.returncode and (error is True or data.get("error", {}).get("code") == error),
                    (args, p.returncode, error, str(data)[:960]))
        else:
            require(p.returncode == 0, (args, p.stderr[-470:], str(data)[:820]))
        if validator:
            issue = next(validator.iter_errors(data), None)
            require(not issue, (args, issue.message[:930] if issue else ""))
        records.append({"command": args[0], "status": p.returncode, "expectedError": error,
                        "seconds": round(time.monotonic() - t, 3)})
        print(len(records), args[0], p.returncode, records[-1]["seconds"], flush=True)
        return data

    call("toolchain", "target", "add", ALIAS, "--from", pack, "--sha256", "0"*64, error="integrity")
    added = call("toolchain", "target", "add", ALIAS, "--from", pack, "--sha256", digest)[0]
    require(added["id"] == digest and added["target"] == TARGET, added)
    require(len(list(store.glob("*.active"))) == 1, "duplicate installations")
    call("toolchain", "target", "verify", TRIPLE, "--sha256", digest)
    installed = {r["id"]: r for r in call("toolchain", "target", "list")}[TARGET]
    execution = installed["execution"]
    available = execution != "unavailable"
    require(installed["installed"] and ALIAS in installed["aliases"], installed)
    if options.execute:
        require(available, "expected Windows execution")
    flags = ("--target", ALIAS, "--offline", "--release")
    doc = call("doctor", "--target", TRIPLE)
    require(doc["compiler"]["targetPack"] == digest and doc["ran"] == available, doc)
    doc = call("doctor", "--target", TARGET, offline_runner=True)
    require(doc["cpp23"] and not doc["ran"] and doc["execution"] == "unavailable", doc)
    tools = call("toolchain", "show", "--target", ALIAS)
    require(tools["family"] == "cxc" and tools["triple"] == TRIPLE and tools["std"]
            and "cx.runtime" in tools["bundledModules"] and tools["execution"] == execution, tools)
    write("cx.toml", '[package]\nname="console"\ncpp=29\nversion="1.0.0"\n'
                     '[target.x86_64-windows.toolchain]\nruntime="shared"\n')
    write("src/main.cpp", '#include <windows.h>\n#include <vector>\n#include <print>\n'
          '#ifndef _WIN64\n#error wrong target\n#endif\n'
          'int main(){std::vector<int> a{22,20}; std::println("windows {}", a.at(0)+a.at(1));}\n')
    write("tests/pe.cpp", r"""#ifndef _WIN64
#error wrong target
#endif
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
int main() {
    namespace fs = std::filesystem;
    auto temp = fs::temp_directory_path() / ("cx-excl-" + std::to_string(std::random_device{}()));
    if (!fs::create_directory(temp)) return 1;
    const auto file = temp / std::filesystem::path(u8"wide \u03bb.dat");
    auto mode = std::ios::noreplace | std::ios::binary | std::ios::in | std::ios::out | std::ios::trunc;
    {
        std::fstream both(file, mode);
        if (!both.put('A')) return 2;
        both.seekg(0);
        if (both.get() != 'A') return 3;
    }
    if (std::fstream(file, mode) || fs::file_size(file) != 1) return 4;
    fs::remove(file);
    fs::remove(temp);
}
""")
    plan = call("project", "plan", "--target", ALIAS)
    require(plan["requestedCompiler"] == "cxc" and plan["targetPack"]["runner"] == execution
            and not plan["blockers"] and not (app / ".cx").exists(), plan)
    call("build", *flags, "--compiler", "gcc", error="target")
    call("build", *flags, "--asan", error="target")
    call("toolchain", "pin", "cxc", "--target", TRIPLE)
    build = call("build", *flags, "--locked", offline_runner=True)
    require(build["compiler"]["runtime"] == "shared", build["compiler"])
    repeated = call("build", "--target", TARGET, "--offline", "--locked", "--release")
    require(repeated["compiled"] == 0 and repeated["cached"] > 0, repeated.get("timings"))
    require(all(v["status"] == "cached" for v in repeated["linkDetails"].values()), repeated["linkDetails"])
    call("run", *flags, "--locked", offline_runner=True, error="target")
    call("run", *flags, "--sandbox", error="target")
    if execution == "wsl-interop":
        call("run", *flags, "--timeout", "1", error="target")
    call("pkg", "pack", *flags, "--smoke", error="pack")
    if available:
        run = call("run", *flags, "--locked")
        require(run["runner"] == execution and run["stdout"].strip() == "windows 42", run)
        pe(Path(run["executable"]))
        test = call("test", *flags)
        require(test["passed"] == 1 and test["measurement"]["execution"] == execution, test)
        caps = call("toolchain", "capabilities", "--target", TARGET, "--probe", "pattern-matching", "--probe", "std.print")
        require(all(p["execution"] == execution and p["status"] == "pass" for p in caps["probes"]), caps)
    packed = call("pkg", "pack", *flags, "--split-debug")
    require(packed["executable"] == "bin/console.exe" and packed["debug"], packed.get("debug"))
    bundled = set(packed["bundledLibraries"])
    require({"bin/libgcc_s_seh-1.dll", "bin/libstdc++-6.dll"}.issubset(bundled)
            and "bin/libgomp-1.dll" not in bundled, bundled)

    def relocate(data, label, expected):
        directory = root / label
        with tarfile.open(data["archive"]["path"]) as archive:
            archive.extractall(directory, filter="data")
        program = directory / data["executable"]
        pe(program)
        if available:
            cmd = [program]
            if execution == "external-windows":
                cmd.insert(0, env["CX_WINDOWS_RUNNER"])
            p = subprocess.run(cmd, cwd=root, env=env, capture_output=True, timeout=45)
            require(not p.returncode and p.stdout.strip() == expected, (p.returncode, p.stdout, p.stderr))
    relocate(packed, "unpacked console", b"windows 42")
    write("cx.toml", '[package]\nname="collision"\n[target.windows-x64-gnu]\n[target.x86_64-windows]\n')
    call("project", "plan", "--target", TARGET, error="target")
    trial = root / "strict"
    write("cx.toml", '[package]\nname="trial"\ncpp=29\n', trial)
    write("src/main.cpp", 'int read(int* p){return *p;}\nint main(){return 0;}\n', trial)
    denial = call("check", "--target", ALIAS, "--strict", cwd=trial, error=True)
    require("CX100" in str(denial), denial)
    write("src/main.cpp", 'import cx.runtime;\nint main(){return cx::rt::println("bare") ? 0 : 1;}\n', trial)
    bare = call("pkg", "pack", *flags, "--runtime", "freestanding", cwd=trial)
    require([s.lower() for s in bare["runtimeLibraries"]] == ["kernel32.dll"], bare["runtimeLibraries"])
    relocate(bare, "no CRT", b"bare")
    if options.modules:
        write("src/main.cpp", 'import std;\nint main(){std::vector<int> n{40,2};'
              'std::println("cxlib++ {}",n[0]+n[1]);return 0;}\n', trial)
        minimal = call("pkg", "pack", *flags, "--runtime", "freestanding", cwd=trial)
        require([s.lower() for s in minimal["runtimeLibraries"]] == ["kernel32.dll"],
                minimal["runtimeLibraries"])
        relocate(minimal, "no CRT with std", b"cxlib++ 42")
        write("src/main.cpp", 'import std;\nimport cx.json;\nint main(){auto j=cx::json::parse("42");'
              'if(!j) return 1;std::println("{}",cx::json::stringify(*j));}\n', trial)
        module = call("pkg", "pack", *flags, cwd=trial)
        relocate(module, "module app", b"42")
    native = root / "native"
    write("cx.toml", '[workspace]\ndefault="app"\n[workspace.members]\n'
          'app="app"\nowner="owner"\nleaf="leaf"\nbase="base"\n', native)
    for name, kind, dep, source in (
        ("base", "static", "", "int base(){return 40;}"),
        ("leaf", "shared", "base", "int base();int leaf(){return base()+1;}"),
        ("owner", "shared", "leaf", "int leaf();int owner(){return leaf()+1;}"),
        ("app", "app", "owner", '#include <cstdio>\nint owner();int main(){std::printf("%d",owner());}')):
        deps = f'[dependencies]\n{dep}="workspace"\n' if dep else ""
        write(name + "/cx.toml", f'[package]\nname="{name}"\ncpp=29\n{deps}[native]\nkind="{kind}"\n'
              f'sources=["{name}/part.cpp"]\n[native.target.x86_64-windows]\nstack-size=8388608\n', native)
        write(name + "/part.cpp", source + "\n", native)
    build = call("build", *flags, cwd=native)
    require("-Wl,--stack,8388608" in build["links"]["app"], build["links"]["app"])
    require(build["links"]["base"][0].endswith("/bin/ar"), build["links"]["base"])
    dynamic = call("pkg", "pack", *flags, cwd=native)
    require({"bin/libowner.dll", "bin/libleaf.dll"} <= set(dynamic["bundledLibraries"]),
            dynamic["bundledLibraries"])
    relocate(dynamic, "transitive DLLs", b"42")
    if options.generators:
        aurora = root / "aurora"
        shutil.copytree(ROOT / "examples/aurora", aurora, ignore=shutil.ignore_patterns(".cx", "cx.lock"))
        apps = call("build", *flags, "--allow-tools", cwd=aurora)
        roles = {(unit["executionRole"], unit["triple"]) for unit in apps["units"]}
        require(("target", TRIPLE) in roles and any(r == "host" and "linux" in t for r, t in roles), roles)
        if available:
            require("aurora / alpha preview" in call("run", *flags, "--allow-tools", cwd=aurora)["stdout"], "bad generator")
    dll = store / digest / TRIPLE / "bin/libstdc++-6.dll"
    with dll.open("r+b") as f:
        f.write(b"xx")
    call("toolchain", "target", "verify", TARGET, error="integrity")
    return {"format": "cx-mingw-tests/1", "targetPack": digest, "execution": execution,
            "checks": records, "passed": len(records), "modules": options.modules,
            "generators": options.generators, "schemaValidated": options.validate}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("cx", "pack", "work"):
        parser.add_argument("--" + name, type=Path, required=True)
    parser.add_argument("--sha256", required=True)
    parser.add_argument("--json", type=Path)
    for switch in ("developer", "validate", "execute", "generators", "modules"):
        parser.add_argument("--" + switch, action="store_true")
    args = parser.parse_args()
    args.work.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=args.work, prefix="cx mingw ") as temp:
        result = suite(args, Path(temp).resolve())
    if args.json:
        args.json.write_text(json.dumps(result, indent=2) + "\n")
    print("PASS", result["passed"], result["execution"])
