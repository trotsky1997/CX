#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Build and run real WebAssembly modules on a clean search path."""
import argparse
from hashlib import sha256
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]
WASI = ("wasm32-wasi", "wasm32-wasip2", "wasm32-wasip3")
BARE = "wasm32-unknown-unknown"
ALL = (*WASI, BARE)


def require(condition, diagnostic):
    if not condition:
        raise RuntimeError(str(diagnostic)[:1800])


def suite(args, root):
    cx = args.cx.resolve(strict=True)
    sdk = args.pack.resolve(strict=True)
    meta = sdk / "toolchain.json"
    require(sha256(meta.read_bytes()).hexdigest() == args.sha256, "target digest mismatch")
    env = {k: v for k, v in os.environ.items() if k.upper() in (
           "COMSPEC", "SYSTEMROOT", "WINDIR", "PATHEXT", "LANG", "LC_ALL")}
    store = root / "targets"
    env.update(CX_TARGET_STORE=str(store), CX_SDK_STORE=str(root / "tools"), PATH="",
               HOME=str(root), TMPDIR=str(root), USERPROFILE=str(root), TEMP=str(root),
               TMP=str(root), NO_COLOR="1", CX_MUST_NOT_LEAK="private")
    app = root / "two packages"
    shutil.copytree(ROOT / "examples/wasm-aurora", app, ignore=shutil.ignore_patterns(".cx", "cx.lock"))
    validator = None
    if args.validate:
        from jsonschema import Draft202012Validator
        schema = json.loads((ROOT / "schema/automation.schema.json").read_bytes())
        Draft202012Validator.check_schema(schema)
        validator = Draft202012Validator(schema)
    rows = []

    def call(*cmd, cwd=app, fail=None, status=0, preserve_path=False, no_secret=False, stdin=b""):
        start = time.perf_counter()
        settings = dict(env)
        if preserve_path:
            settings["PATH"] = os.environ["PATH"]
        p = subprocess.run([cx, "--json", *cmd], cwd=cwd, env=settings,
                           capture_output=True, timeout=600, input=stdin)
        elapsed = round(time.perf_counter() - start, 3)
        try:
            data = json.loads(p.stdout)
        except Exception as ex:
            raise RuntimeError((cmd[:3], p.stdout[:400], p.stderr[-600:])) from ex
        require((p.returncode == status if status is not None else p.returncode != 0),
                (cmd[:4], p.returncode, p.stderr[-540:], str(data)[:1000]))
        if fail:
            require(data["error"]["code"] == fail, (cmd[:4], data))
        if no_secret:
            require(b"s3cr3t" not in p.stderr, "verbose output disclosed a WASI value")
        if validator:
            issue = next(validator.iter_errors(data), None)
            if issue:
                raise RuntimeError((cmd[:3], "schema", issue.message[:570]))
        target = cmd[cmd.index("--target") + 1] if "--target" in cmd else None
        row = {"command": cmd[0], "status": p.returncode, "seconds": elapsed}
        if target:
            row["target"] = target
        if isinstance(data, dict) and "format" in data:
            row["format"] = data["format"]
        rows.append(row)
        print(f"{len(rows):02} {cmd[0]} {target or ''} {p.returncode} {elapsed}s", flush=True)
        return data

    call("toolchain", "target", "add", "wasm32-wasi", "--from", sdk, "--sha256", "0"*64, status=1, fail="integrity")
    installed = call("toolchain", "target", "add", "wasm32-wasip3", "--from", sdk, "--sha256", args.sha256)[0]
    require(installed["id"] == args.sha256 and installed["verification"] == "all files", installed)
    listing = {r["id"]: r for r in call("toolchain", "target", "list")}
    for t in ALL:
        require(listing[t]["installed"] and listing[t]["execution"] == "wasmtime", listing[t])
    require(len(list(store.glob("*.active"))) == 1, "one pack must serve all Wasm targets")
    call("toolchain", "target", "verify", BARE, "--sha256", args.sha256)
    for t in ALL:
        doc = call("doctor", "--target", t)
        require(doc["cpp23"] and doc["compiler"]["targetPack"] == args.sha256, doc)
        require(doc["compiler"]["wasm"]["target"] == t, doc)
    details = call("toolchain", "show", "--target", "wasm32-wasip1")
    require(details["triple"] == "wasm32-unknown-wasip1" and details["runner"] == "wasmtime", details)
    plan = call("project", "plan", "--target", WASI[1])
    require(plan["requestedCompiler"] == "clang" and not plan["blockers"], plan)
    require(not (app / ".cx").exists(), "plan must not build or generate files")
    require(call("toolchain", "pin", "--target", WASI[1])["compiler"]["wasm"]["simd128"], "pin lost project flags")
    matrix = call("build", "--all-targets", "--release", "--offline")
    require(matrix["passed"] == 4 and not matrix["failed"], matrix)
    lock = json.loads((app / "cx.lock").read_bytes())
    require(len(lock["requests"]) == 4, "one request per target")
    outputs = {}
    for i, t in enumerate(ALL):
        opts = ("--target", t, "--release", "--locked", "--offline")
        repeat = call("build", *opts)
        require(repeat["compiled"] == 0 and repeat["cached"] == 2, repeat["timings"])
        require(all(v["status"] == "cached" for v in repeat["linkDetails"].values()), repeat["linkDetails"])
        exe = Path(repeat["outputs"]["app"])
        outputs[t] = exe
        require(exe.suffix == ".wasm" and exe.is_file(), exe)
        inspect = call("backend", "wasm", "inspect", exe, "--target", t)
        require(inspect["valid"] and inspect["kind"] == ("component" if i in (1, 2) else "module"), inspect)
        if t == BARE:
            require(any(e["name"] == "blend" and e["kind"] == "function" for e in inspect["exports"]), inspect)
            run = call("run", *opts, "--invoke", "blend", "--", "16", "240", "128")
            require(run["stdout"].strip() == "128", run)
            host_node = shutil.which("node") if args.node else None
            if args.node:
                require(host_node, "node is missing")
                node = subprocess.run([host_node, app / "bare.mjs", exe], cwd=app, capture_output=True, timeout=30)
                require(node.returncode == 0 and node.stdout.strip() == b"aurora 128", node.stderr)
        else:
            if i:
                require(f"wasi:cli/run@0.{i+1}." in inspect["wit"], "unexpected WIT revision")
            run = call("run", *opts, "--sandbox", "--timeout", "8")
            require(run["stdout"] == "aurora 128\n" and run["runner"] == "wasmtime", run)
            standalone = call("backend", "wasm", "run", exe)
            require(standalone["stdout"] == run["stdout"] and standalone["target"] == t, standalone)
            tests = call("test", *opts, "--sandbox")
            require(tests["passed"] == 1 and tests["execution"] == tests["measurement"]["execution"] == "wasmtime", tests)
    require(len(set(outputs.values())) == 4, "different targets collided")
    call("backend", "wasm", "validate", outputs[WASI[1]], "--target", WASI[2], status=1, fail="wasm")
    call("backend", "wasm", "validate", outputs[BARE], "--target", WASI[1], status=1, fail="wasm")
    call("backend", "wasm", "validate", outputs[WASI[0]])
    call("backend", "wasm", "run", outputs[WASI[0]], "--wasm-fuel", "1", status=None)
    call("backend", "wasm", "run", outputs[WASI[0]], "--wasm-memory", "65536", status=None)
    require(call("backend", "wasm", "run", outputs[BARE], "--invoke", "blend", "--", "0", "255", "127")["stdout"].strip() == "127", "wrong export")
    (app / "stdout.txt").write_bytes(b"aurora 128\n")
    packed = call("pkg", "pack", "--target", WASI[2], "--smoke", "--expect-stdout", "stdout.txt",
                  "--offline", "--locked", preserve_path=True)
    require(packed["executable"] == "bin/aurora.wasm" and packed["verification"]["execution"] == "wasmtime", packed)
    caps = call("toolchain", "capabilities", "--target", WASI[1], "--probe", "std.expected", "--probe", "std.print")
    require(all(p["execution"] == "wasmtime" and p["status"] == "pass" for p in caps["probes"]), caps)
    call("build", "--target", WASI[0], "--compiler", "cxc", status=1, fail="target")
    call("run", "--target", BARE, status=1, fail="wasm")
    call("run", "--target", WASI[2], "--invoke", "blend", status=1, fail="wasm")
    call("run", "--target", WASI[0], "--strict", status=1, fail="safety")
    call("build", "--target", WASI[0], "--cuda", status=1, fail="wasm")

    # Arbitrary binaries are validated before running. A header alone is insufficient.
    (root / "bad.wasm").write_bytes(b"\0asm\1\0\0\0\7\5\1")
    (root / "other.bin").write_bytes(b"not a module")
    for filename in ("bad.wasm", "other.bin"):
        call("backend", "wasm", "run", root / filename, status=1, fail="wasm")
    wat = root / "plain.wat"
    binary = root / "plain.wasm"
    wat.write_text('(module (func (export "sum") (param i32 i32) (result i32) local.get 0 local.get 1 i32.add))')
    call("backend", "wasm", "assemble", wat, "--out", binary)
    call("backend", "wasm", "disassemble", binary, "--out", root / "back.wat")
    call("backend", "wasm", "assemble", wat, "--out", binary, status=1, fail="exists")
    require(call("backend", "wasm", "run", binary, "--invoke", "sum", "--", "-13", "55")["stdout"].strip() == "42", "wrong sum")
    require("sum" in (root / "back.wat").read_text(), "missing function name")
    (root / "loop.wat").write_text('(module (func (export "_start") (loop br 0)))')
    call("backend", "wasm", "assemble", root / "loop.wat", "--out", root / "loop.wasm")
    timeout = call("backend", "wasm", "run", root / "loop.wasm", "--timeout", "1", status=None)
    require(not timeout["ok"] and timeout["timeoutSeconds"] == 1, timeout)
    # Directory and environment access are explicit CLI grants, absent by default.
    (root / "env.cpp").write_text(r"""
#include <cstdio>
#include <cstdlib>
int main(int argc,char** argv) {
    if (std::getenv("CX_MUST_NOT_LEAK")) return 10;
    auto value = std::getenv("MODE");
    if(argc!=2) return 11;
    std::printf("%s:%s:", argv[1], value ? value : "empty");
    auto f = std::fopen("/fixtures/name","r");
    if(!f) return std::puts("closed") < 0;
    int c = std::fgetc(f); std::fclose(f);
    std::printf("%c\n", c);
}
""")
    data = root / "host files"
    data.mkdir()
    (data / "name").write_bytes(b"X")
    cmd = ("run", root / "env.cpp", "--target", WASI[0], "--offline", "--wasm-fuel", "2000000")
    require(call(*cmd, "--", "--user")["stdout"] == "--user:empty:closed\n", "ambient grant")
    exposed = call(*cmd, "-v", "--wasi-dir", str(data)+"::/fixtures", "--wasi-env", "MODE=read",
                   "--wasi-env", "UNUSED=s3cr3t", "--", "--user", no_secret=True)
    require(exposed["stdout"] == "--user:read:X\n" and exposed["wasm"]["directories"] == 1, exposed)
    call(*cmd, "--sandbox", "--wasi-dir", str(data)+"::/fixtures", status=1, fail="permission")
    call(*cmd, "--wasi-dir", str(data)+"::/../x", status=1, fail="wasm")
    call(*cmd, "--wasi-env", "MODE", status=1, fail="wasm")
    (root / "throws.cpp").write_text('#include <cstdio>\nint main(int argc,char**){try {throw argc;} catch(int i){std::printf("%d\\n",i);}}\n')
    (root / "addition.cpp").write_text('extern "C" int sum(int a,int b){return a+b;}\n')
    (root / "module.cpp").write_text('import std;\nint main(){std::vector<int> v{1, 2, 3}; for(int n : v) std::println("{}", n);}\n')
    for target in WASI:
        test = call("run", root / "throws.cpp", "--target", target, "--cpp", "29", "--release", "--wasm-exceptions")
        require(test["stdout"] == "1\n", test)
        if args.modules:
            test = call("run", root / "module.cpp", "--target", target)
            require(test["stdout"] == "1\n2\n3\n", test)
    for target in (BARE, WASI[0]):
        reactor = ["--wasm-reactor"] if target != BARE else []
        test = call("run", "--wasm-export", "sum", root / "addition.cpp", "--target", target,
                    *reactor, "--invoke", "sum", "--", "-13", "55")
        require(test["stdout"].strip() == "42", test)
    call("run", root / "addition.cpp", "--target", BARE, "--wasm-export", "sum,--flag",
         "--invoke", "sum", status=1, fail="wasm")
    native = root / "sources"
    native.mkdir()
    (native / "cx.toml").write_text('[package]\nname="mixed"\n[native]\nkind="app"\nsources=["value.c","main.cpp"]\n[wasm]\nexceptions=false\n')
    (native / "value.c").write_text("int value(void){return 42;}\n")
    (native / "main.cpp").write_text('#include <cstdio>\nextern "C" int value();\nint main(){std::printf("%d\\n",value());}\n')
    test = call("run", "--target", WASI[0], cwd=native)
    require(test["stdout"] == "42\n" and test["compiler"]["wasm"]["exceptions"] is False, test)
    with (native / "cx.toml").open("a") as f:
        f.write('initial-memory=42\n')
    call("check", "--target", WASI[0], cwd=native, status=1, fail="wasm")
    # Test an installed copy only. Preserve the original input pack.
    victim = Path(installed["path"]) / "share/wasi-sysroot/lib/wasm32-wasip2/libc.a"
    with victim.open("ab") as f:
        f.write(b"x")
    call("toolchain", "target", "verify", WASI[0], status=1, fail="integrity")
    call("run", "--target", WASI[1], "--locked", "--offline", status=1, fail="integrity")
    return {"format": "cx-wasm-tests/1", "checks": rows, "targetPack": args.sha256, "schemaValidated": args.validate,
            "standardModules": args.modules, "node": args.node, "targets": ALL, "passed": len(rows)}


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--cx", type=Path, required=True)
    ap.add_argument("--pack", type=Path, required=True)
    ap.add_argument("--work", type=Path, required=True)
    ap.add_argument("--sha256", required=True)
    ap.add_argument("--json", type=Path)
    ap.add_argument("--validate", action="store_true")
    ap.add_argument("--modules", action="store_true")
    ap.add_argument("--node", action="store_true")
    args = ap.parse_args()
    args.work.mkdir(exist_ok=True, parents=True)
    with tempfile.TemporaryDirectory(dir=args.work) as directory:
        result = suite(args, Path(directory).resolve())
    if args.json:
        args.json.write_text(json.dumps(result, indent=2) + "\n")
    print("Passed", result["passed"], "WebAssembly checks")


if __name__ == "__main__":
    main()
