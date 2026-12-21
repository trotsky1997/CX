"""Compile and run the CX Core consumer matrix. No network or global build tree."""
import argparse
import hashlib
import json
from pathlib import Path
import os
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

    def run(*cmd, reject=False, timeout=180, env=None):
        result = subprocess.run(list(map(str, cmd)), cwd=work, capture_output=True, timeout=timeout, env=env)
        text = (result.stdout + result.stderr).decode("utf-8", "replace")
        if (result.returncode == 0) == reject:
            raise RuntimeError(f"{cmd} returned {result.returncode}\n{text[-4000:]}")
        if not reject and "--json" in cmd:
            return result.stdout.decode("utf-8")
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
    files = [base / p.relative_to(ROOT) for p in (ROOT / "support/cx/core").glob("*.hpp")]
    files.extend([support / "cx/core.hpp", support / "cx/core.cppm", headers / "contracts.json",
                  base / "third_party/include/nlohmann/json.hpp"])
    for p in files:
        assert p.resolve().is_relative_to(base.resolve()), p
        assert p.read_bytes() == (ROOT / p.relative_to(base)).read_bytes(), f"stale SDK file {p}"
    report["installed"] = bool(args.sdk)
    if not args.sdk:
        report["skipped"].append("installed SDK")
    report["inputs"] = {p.relative_to(base).as_posix(): hashlib.sha256(p.read_bytes()).hexdigest()
                        for p in sorted(files)}
    report["coreBytes"] = sum(p.stat().st_size for p in files[:-1])
    if args.sdk:
        report["sdkBytes"] = sum(p.stat().st_size for p in base.rglob("*")
                                 if p.is_file() and not p.is_symlink())
    symbols = json.loads((headers / "contracts.json").read_text(encoding="utf-8"))["symbols"]
    assert len({s["signature"] for s in symbols}) == len(symbols)
    lean_file = ROOT / "formal/core/Core.lean"
    lean = lean_file.read_text(encoding="utf-8")
    names = {"CX.Core." + name for name in re.findall(r"^theorem (\w+) ", lean, re.M)}
    assert names and names == {n for s in symbols for n in s["obligations"]}
    for s in symbols:
        assert (support / s["header"]).is_file()
        assert not s["proofs"], "new proof evidence requires review"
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
        argument = "--table" if name == "strict_arithmetic" else support
        report["checks"][name] = run(target, argument, timeout=45).strip() or "passed"
        report["measurements"][name]["run_seconds"] = time.perf_counter()-start
        return target

    empty = work / "empty.cpp"
    empty.write_text("int main() {}\n")
    build("empty", empty, "-O2")
    small = build("lookup", ROOT / "examples/core/lookup.cpp", "-O2", "-fno-exceptions")
    if shutil.which("nm"):
        demangled = run("nm", "-C", small)
        for unwanted in ["nlohmann::", "cx::core::async::", "cx::core::transfer("]:
            assert unwanted not in demangled, unwanted
    else:
        report["skipped"].append("nm")
    probe = work / "free.cpp"
    probe.write_text("""#include <cx/core/scalar.hpp>
static_assert(cx::core::fits<int,0,99>(98u) && !cx::core::valid_slice(99,99,1));
""")
    run(cxx,*flags,"-ffreestanding","-fno-exceptions","-fsyntax-only",probe)
    report["checks"]["freestanding"] = "passed"
    for name in ("core", "model", "strict_arithmetic", "transfer"):
        build(name, ROOT / f"tests/core/{name}.cpp")
    table = (work / "arithmetic.bin").read_bytes()
    assert len(table) == 2 * 256 * 256 * 3 * 2
    report["arithmetic"] = {"operations": len(table) // 2, "sha256": hashlib.sha256(table).hexdigest(),
                            "compared": ["host", "wide-int"]}

    def compare_table(label, path):
        other = path.read_bytes()
        assert len(other) == len(table), (label, len(other))
        if other != table:
            row = next(i // 2 for i, pair in enumerate(zip(table, other)) if pair[0] != pair[1])
            pair, op = divmod(row, 3)
            domain, index = divmod(pair, 65536)
            a, b = divmod(index, 256)
            raise AssertionError((label, a - domain*128, "+-*"[op], b - domain*128))
        report["arithmetic"]["compared"].append(label)

    build("reference", ROOT / "tests/core/reference.cpp", "-I", ROOT / "src",
          "-I", base / "third_party/include")
    if args.modules:
        named = work / "named"
        named.mkdir()
        # Use a separate BMI directory for the interface that CX scans.
        common = [cxx, *flags, "-fmodules-ts"]
        for step in [
            ["-DCX_CORE_NAMED_INTERFACE=1", "-x", "c++", "-c", support / "cx/core.cppm",
             "-o", "core-module.o"],
            [ROOT / "tests/core/module.cpp", ROOT / "tests/core/header.cpp", "core-module.o",
             "-o", "mixed" + suffix],
        ]:
            subprocess.run([*common, *step], cwd=named, check=True, timeout=180)
        run(named / ("mixed" + suffix))
        report["checks"]["named"] = "passed"
        # Keep the same name and BMI, changing only the consumer dialect.
        (named / "mismatch.cpp").write_text("import cx.core;\n")
        wrong = subprocess.run([cxx, "-std=c++20", "-fmodules-ts", "-fsyntax-only", "mismatch.cpp"],
                               cwd=named, capture_output=True, timeout=45)
        assert wrong.returncode and b"cx.core" in wrong.stderr, wrong.stderr
        report["checks"]["incompatible_bmi"] = "rejected"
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
    else:
        report["skipped"].append("documentation examples")
    if args.bench:
        build("copy", ROOT/"tests/core/bench.cpp", "-O2")
        raw = report["checks"].pop("copy")
        trials = {}
        for line in raw.splitlines():
            size, mode, accelerated, elapsed, peak, throughput = map(int, line.split())
            key = f"{size}:" + ["std", "auto", "buffered"][mode]
            assert peak <= 65536 and elapsed > 0 and throughput > 0
            trials.setdefault(key, []).append({"ns": elapsed, "accelerated": bool(accelerated),
                                              "peak_buffered_bytes": peak, "bytes_per_second": throughput})
        assert len(trials) == 6 and all(len(t) == 5 for t in trials.values())
        report["copy"] = {k: {"samples": a, "median_ns": statistics.median(x["ns"] for x in a)}
                          for k, a in trials.items()}
        from core_cost import measure
        cost = work / "cost"
        cost.mkdir()
        report["compilation"] = measure(cxx, base, cost)
    else:
        report["skipped"].append("benchmarks")
    if args.lean:
        from core_proofs import replay
        report["lean"] = run(args.lean, "--version").strip()
        report["proofReport"] = replay(run, args.lean, lean_file, names, work)
        report["checks"]["model_theorems"] = len(names)
        compare_table("Lean", work / "lean-arithmetic.bin")
    else:
        report["skipped"].append("Lean")
    if args.cx:
        cx = Path(args.cx).resolve()
        if args.sdk:
            assert cx == (base / "bin" / ("cx" + suffix)).resolve()
        report["cxSha256"] = hashlib.sha256(cx.read_bytes()).hexdigest()
        cmd = [cx,"doc","reference"]
        data = json.loads(run(*cmd,"cx::write","--json"))
        assert data["format"] == "cx-core-reference/1" and len(data["matches"]) == 4
        run(*cmd,"cx::missing","--json",reject=True)
        by_code = json.loads(run(*cmd, "cx.core.out_of_range", "--json"))["matches"]
        assert by_code and all(m["diagnostics"][0]["code"] == "cx.core.out_of_range" for m in by_code)
        sample = json.loads((ROOT / "docs/formal/check.example.json").read_text())
        sample["results"][0]["theorem"] = "CX.Core.accepted"
        attachment = work / "evidence.json"
        attachment.write_text(json.dumps(sample))
        query = [*cmd, "cx::Bounded::make", "--json", "--proof-report", attachment]
        hit = json.loads(run(*query))["matches"][0]
        assert hit["reported"][0]["trusted"] is False and hit["proofs"] == []
        sample.update(ok=True, exitCode=0)
        attachment.write_text(json.dumps(sample))
        run(*query, reject=True)  # one stale row conflicts with the summary
        if args.lean:
            attachment.write_text(json.dumps(report["proofReport"]))
            linked = set()
            for sym in symbols:
                if not sym["obligations"]:
                    continue
                result = json.loads(run(*cmd, sym["signature"], *query[4:]))
                assert result["report"]["trusted"] is False and len(result["matches"]) == 1
                rows = result["matches"][0]["reported"]
                assert all(not row["trusted"] and row["achieved"] == "model" for row in rows)
                assert {row["theorem"] for row in rows} == set(sym["obligations"])
                linked.update(row["theorem"] for row in rows)
            assert linked == names
            report["checks"]["proof_links"] = len(linked)
        attachment.write_text("{}")
        run(*query, reject=True)
        report["checks"]["cli"] = "passed"
    else:
        report["skipped"].append("installed CLI")
    if args.cxc:
        cxc = Path(args.cxc).resolve()
        if args.sdk:
            assert cxc == (base / "lib/cxc/bin" / ("cxc" + suffix)).resolve()
        runtime = os.environ.copy()
        key = "PATH" if suffix else "LD_LIBRARY_PATH"
        lib = cxc.parent if suffix else cxc.parent.parent / "lib64"
        runtime[key] = os.pathsep.join(filter(None, [str(lib), runtime.get(key)]))
        report["cxcSha256"] = hashlib.sha256(cxc.read_bytes()).hexdigest()
        report["cxc"] = json.loads(run(cxc, "--version", "--json", env=runtime))
        strict = [cxc, "-std=c++23", "--strict", "--portable", "-isystem", support,
                  "-fsyntax-only"]
        cases = ROOT / "tests/core"
        run(*strict, cases / "strict.cpp", env=runtime)
        for name, extra, code in [
            ("strict", ["-DCX_EXPECT_REJECTION"], "CX3003"),
            ("strict_negative", [], "CX2008"),
            ("strict_escape", [], "CX2004"),
            ("strict_escape", ["-DCX_ESCAPE_AT"], "CX2004"),
        ]:
            diagnostic = run(*strict, *extra, cases / f"{name}.cpp", reject=True, env=runtime)
            assert code in diagnostic, diagnostic[-1800:]
            report["checks"][" ".join([name, *extra])] = code
        for test, source, options in [
            ("cxc_arithmetic", "strict_arithmetic", ["-std=c++23"]),
            ("reflection", "model", ["-std=c++26", "-freflection", "-DCX_CORE_REFLECTION"]),
        ]:
            target = work / (test + suffix)
            run(cxc, *options, "-isystem", support, cases / f"{source}.cpp", "-o", target, env=runtime)
            if test == "cxc_arithmetic":
                (work / "arithmetic.bin").unlink()
                run(target, "--table", env=runtime)
                compare_table("CXC", work / "arithmetic.bin")
            else:
                run(target, env=runtime)
            report["checks"][test] = "passed"
        if args.cx and args.sdk:
            shutil.copyfile(ROOT / "examples/core/lookup.cpp", work / "lookup.cpp")
            run(cx, "run", "lookup.cpp", "--compiler", "cxc", "--offline", "--json")
            module = work / "core_module.cpp"
            module.write_text("""#include <cstdio>
import cx.core;
int main() {
    auto x = cx::Bounded<int, 0, 99>::make(21);
    if (!x) return 1;
    auto y = cx::core::try_mul(x->value(), 2);
    if (!y) return 2;
    std::printf("%d", *y);
}
""")
            cmd = [cx, "run", module.name, "--compiler", "cxc", "--offline", "--json"]
            for attempt in range(2):
                payload = json.loads(run(*cmd))
                assert payload["stdout"].strip() == "42"
                if attempt:
                    assert payload["build"]["compiled"] == 0, payload["build"]
            report["checks"]["offline_consumer"] = "passed"
            report["checks"]["offline_module"] = "passed"
    else:
        report["skipped"].extend(["CXC Strict", "CXC reflection", "CXC arithmetic"])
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
    if opts.out and "proofReport" in result:
        proof = Path(opts.out).with_suffix(".proof.json")
        proof.write_text(json.dumps(result["proofReport"], indent=2)+"\n", encoding="utf-8")
    print(encoded)
    if opts.require_all and result["skipped"]:
        raise SystemExit("incomplete release matrix")
