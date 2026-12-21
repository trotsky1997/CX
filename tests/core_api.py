"""Compile and run the CX Core consumer matrix. No network or global build tree."""
import argparse
import hashlib
import json
from pathlib import Path
import platform
import re
import shutil
import subprocess
import tempfile
import time
import statistics

ROOT = Path(__file__).resolve().parents[1]


def run_suite(args, work):
    report = {"host": platform.platform(), "machine": platform.machine(), "checks": {},
              "skipped": [], "measurements": {}}

    def run(*cmd, reject=False, timeout=180):
        result = subprocess.run(list(map(str, cmd)), cwd=work, capture_output=True, timeout=timeout)
        text = (result.stdout + result.stderr).decode("utf-8", "replace")
        if (result.returncode == 0) == reject:
            raise RuntimeError(f"{cmd} returned {result.returncode}\n{text[-4000:]}")
        return text

    cxx = shutil.which(args.cxx)
    if not cxx:
        raise RuntimeError(f"missing compiler: {args.cxx}")
    report["compiler"] = run(cxx, "--version").splitlines()[0]
    base = Path(args.sdk).resolve() if args.sdk else ROOT
    if not args.sdk:
        # Exercise the relocatable public surface with no include search path
        # into the checkout. A real staged SDK can be passed with --sdk.
        base = work / "SDK offline"
        shutil.copytree(ROOT / "support", base / "support")
        shutil.copytree(ROOT / "third_party/include/nlohmann", base / "third_party/include/nlohmann")
    support = base / "support"
    headers = support / "cx/core"
    files = [*headers.glob("*.hpp"), support / "cx/core.hpp", support / "cx/core.cppm",
             headers / "contracts.json"]
    report["inputs"] = {str(p.relative_to(base)): hashlib.sha256(p.read_bytes()).hexdigest()
                        for p in sorted(files)}
    symbols = json.loads((headers / "contracts.json").read_text())["symbols"]
    assert len({s["signature"] for s in symbols}) == len(symbols)
    lean_file = ROOT / "formal/core/Core.lean"
    lean = lean_file.read_text()
    for s in symbols:
        assert (support / s["header"]).is_file()
        assert not s["proofs"], "new proof evidence requires review"
        for name in s["obligations"]:
            assert "theorem " + name.split(".")[-1] + " " in lean
    flags = ["-std=c++23", "-pthread", "-Wall", "-Wextra", "-Werror", "-I", support]
    if args.sanitize:
        flags += ["-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-no-pie"]
    suffix = ".exe" if platform.system() == "Windows" else ""

    def build(name, source, *more):
        target = work / (name + suffix)
        start = time.perf_counter()
        run(cxx, *flags, *more, source, "-o", target)
        report["measurements"][name] = {"build_seconds":time.perf_counter()-start,
                                         "binary_bytes":target.stat().st_size}
        start = time.perf_counter()
        report["checks"][name] = run(target, support, timeout=45).strip() or "passed"
        report["measurements"][name]["run_seconds"] = time.perf_counter()-start
        return target

    empty = work / "empty.cpp"
    empty.write_text("int main() {}\n")
    build("empty", empty, "-O2")
    small = build("lookup", ROOT / "examples/core/lookup.cpp", "-O2", "-fno-exceptions")
    if shutil.which("nm"):
        names = run("nm","-C",small)
        for unwanted in ["nlohmann::", "cx::core::async::", "cx::core::transfer("]:
            assert unwanted not in names, unwanted
    probe = work / "free.cpp"
    probe.write_text("""#include <cx/core/scalar.hpp>
static_assert(cx::core::fits<int,0,99>(98u) && !cx::core::valid_slice(99,99,1));
""")
    run(cxx,*flags,"-ffreestanding","-fno-exceptions","-fsyntax-only",probe)
    report["checks"]["freestanding"] = "passed"
    for name in ("core","model"):
        build(name, ROOT / f"tests/core/{name}.cpp")
    build("reference", ROOT / "tests/core/reference.cpp", "-I", ROOT / "src",
          "-I", base / "third_party/include")
    if args.modules:
        # GCC header units must use the same path spelling and options.
        opts = [*flags, "-fmodules-ts"]
        run(cxx,*opts,"-x","c++-header",support / "cx/core.hpp")
        run(cxx,*opts,"-x","c++","-c",support / "cx/core.cppm","-o","core-module.o")
        build("mixed",ROOT/"tests/core/module.cpp","-fmodules-ts",
              ROOT/"tests/core/header.cpp","core-module.o")
    else:
        report["skipped"].append("mixed module / header")
    if args.examples:
        (work / "port.json").write_text("443")
        docs = (ROOT / "docs/core-api.md").read_text(encoding="utf-8")
        examples = re.findall(r"```cpp\n(.*?)```", docs, re.S)
        assert len(examples) >= 3
        for i, source in enumerate(examples):
            example = work / f"doc{i}.cpp"
            example.write_text(source, encoding="utf-8")
            build(f"doc{i}", example)
    if args.bench:
        build("copy", ROOT/"tests/core/bench.cpp", "-O2")
        raw = report["checks"].pop("copy")
        trials = {}
        for line in raw.splitlines():
            size, mode, accelerated, elapsed = map(int, line.split())
            key = f"{size}:" + ["std", "auto", "buffered"][mode]
            trials.setdefault(key, []).append({"ns": elapsed, "accelerated": bool(accelerated)})
        assert len(trials) == 6 and all(len(t) == 5 for t in trials.values())
        report["copy"] = {k: {"samples": a, "median_ns": statistics.median(x["ns"] for x in a)}
                          for k, a in trials.items()}
    if args.cx:
        cx = Path(args.cx).resolve()
        cmd = [cx,"doc","reference"]
        data = json.loads(run(*cmd,"cx::write","--json"))
        assert data["format"] == "cx-core-reference/1" and len(data["matches"]) == 4
        run(*cmd,"cx::missing","--json",reject=True)
        sample = json.loads((ROOT / "docs/formal/check.example.json").read_text())
        sample["results"][0]["theorem"] = "CX.Core.accepted"
        attachment = work / "evidence.json"
        attachment.write_text(json.dumps(sample))
        query = [*cmd, "cx::Bounded::make", "--json", "--proof-report", attachment]
        hit = json.loads(run(*query))["matches"][0]
        assert hit["reported"][0]["trusted"] is False and hit["proofs"] == []
        attachment.write_text("{}")
        run(*query, reject=True)
        report["checks"]["cli"] = "passed"
    else:
        report["skipped"].append("installed CLI")
    if args.cxc:
        cxc = Path(args.cxc).resolve()
        strict = [cxc,"-std=c++23","--strict","--portable","-isystem",support,
                  "-fsyntax-only",ROOT/"tests/core/strict.cpp"]
        run(*strict)
        assert "CX3003" in run(*strict,"-DCX_EXPECT_REJECTION",reject=True)
        assert "CX2008" in run(*strict[:-1], ROOT/"tests/core/strict_negative.cpp", reject=True)
        report["checks"]["strict"] = "passed"
        target = work / ("reflected" + suffix)
        run(cxc,"-std=c++26","-freflection","-DCX_CORE_REFLECTION","-I",support,
            ROOT/"tests/core/model.cpp","-o",target)
        run(target)
        report["checks"]["reflection"] = "passed"
    else:
        report["skipped"].extend(["CXC Strict","CXC reflection"])
    if args.lean:
        report["lean"] = run(args.lean,"--version").strip()
        run(args.lean,lean_file)
        report["checks"]["model_theorems"] = "passed"
    else:
        report["skipped"].append("Lean")
    return report


if __name__ == "__main__":
    if not __debug__:
        raise SystemExit("run without -O so assertions remain enabled")
    parser = argparse.ArgumentParser()
    parser.add_argument("--cxx",default="g++")
    for flag in ("sdk","cx","cxc","lean","out"):
        parser.add_argument("--"+flag)
    for flag in ("modules","sanitize","bench","examples","require-all"):
        parser.add_argument("--"+flag,action="store_true")
    opts = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="cx core ") as temp:
        result = run_suite(opts,Path(temp))
    encoded = json.dumps(result,indent=2)
    if opts.out:
        Path(opts.out).write_text(encoded+"\n",encoding="utf-8")
    print(encoded)
    if opts.require_all and result["skipped"]:
        raise SystemExit("incomplete release matrix")
