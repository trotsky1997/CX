# SPDX-License-Identifier: Apache-2.0
"""Prove one pure, closed u8 replacement and optionally measure it locally.

The translation from the restricted CXC input to the Nat terms is trusted.
Only the generated terms enter Lean. A passing transform is scoped to this
pair of translation units and this target, never applied to the user's tree.
"""
from copy import deepcopy
import json
import os
from pathlib import Path
import platform
from statistics import median
import subprocess
import tempfile
import time

from evidence import digest, inside, key
from extract import FLAGS, extract, rows
from kernel import check_source
from project import ConfigError
import runner


_CODES = {"failed": "CXF101", "blocked": "CXF102", "stale": "CXF103",
          "unsupported": "CXF104", "timeout": "CXF105", "error": "CXF106"}
_VARIANTS = ("original", "candidate")
_CALLS = 1 << 22


class _Reject(Exception):
    def __init__(self, status, message):
        self.status = status
        super().__init__(message)


def _source(root, name):
    path = root / name
    if (not path.is_relative_to(root) or ".." in path.parts or path.resolve() != path or
            not path.is_file() or path.stat().st_size > 16384):
        raise _Reject("unsupported", "expected a small regular translation unit inside this package")
    return path


def _prove(irs, args, tools, policy):
    # Bind the independent expected proposition to both extracted terms, not
    # to a user-supplied proof name or to a previous result for this symbol.
    expressions = [ir["leanExpression"] for ir in irs]
    conditions = " ∧ ".join(f"({ir['leanStatement']})" for ir in irs)
    variables = " ".join(args)
    domain = f"∀ {variables} : Nat, " + "".join(f"{v} < 256 → " for v in args)
    expected = f"{conditions} ∧ ({domain}({expressions[0]}) = ({expressions[1]}))"
    spec = f"""namespace Spec
def original ({variables} : Nat) : Nat := {expressions[0]}
def candidate ({variables} : Nat) : Nat := {expressions[1]}
def equivalent : Prop := {conditions} ∧ ({domain}original {variables} = candidate {variables})
end Spec
"""
    proof = f"""import Spec
namespace Proofs
theorem equivalent : Spec.equivalent := by
  unfold Spec.equivalent
  refine ⟨?_, ?_, ?_⟩
  · intros
    first | omega | split <;> omega | split <;> split <;> omega
  · intros
    first | omega | split <;> omega | split <;> split <;> omega
  · intro {variables} {' '.join('h' + v for v in args)}
    unfold Spec.original Spec.candidate
    first | rfl | omega | split <;> omega | split <;> split <;> omega | simp [Nat.mul_two] <;> omega
end Proofs
"""
    result = check_source(spec, proof, {"statement": "Spec.equivalent", "theorem": "Proofs.equivalent"},
                          tools, policy, expected=expected)
    return result, dict(statement=expected, spec=spec, proof=proof)


def _harness(signature, arity):
    qualified, _, params = signature.partition("(")
    namespace, _, name = qualified.rpartition("::")
    declaration = f"unsigned char {name}({params};"
    if namespace:
        declaration = f"namespace {namespace} {{ {declaration} }}"
    arguments = ("static_cast<unsigned char>(i >> 8), " if arity == 2 else "") + "static_cast<unsigned char>(i)"
    # Separate translation units without LTO force the timed calls to occur.
    return f"""#include <chrono>
#include <cstdio>
{declaration}
int main() {{
    using Clock = std::chrono::steady_clock;
    unsigned long long sum = 0;
    const auto start = Clock::now();
    for (unsigned i = 0; i < {_CALLS}; ++i)
        sum += ::{qualified}({arguments});
    const auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start);
    std::printf("%lld %llu\\n", static_cast<long long>(elapsed.count()), sum);
}}
"""


def _decision(samples, threshold):
    paired = [(s["original"], s["candidate"]) for s in samples]
    summary = {}
    for v in _VARIANTS:
        values = [s[v] for s in samples]
        center = median(values)
        summary[v] = {"medianNs": center, "madNs": median(abs(t - center) for t in values)}
    base, candidate = (summary[v]["medianNs"] for v in _VARIANTS)
    reduction = 100 * (base - candidate) / base
    wins = sum(right < left for left, right in paired)
    select = reduction > threshold and wins * 4 >= len(samples) * 3
    return {"summary": summary, "reductionPercent": reduction, "candidateWins": wins,
            "minSpeedupPercent": threshold, "decision": "candidate" if select else "original"}


def _benchmark(folder, cxc, signature, arity, values, threshold):
    def checked(argv):
        p = runner.run(argv, folder)
        if p.returncode:
            raise _Reject("error", "benchmark tool failed: " + p.stderr[:512])
        return p.stdout

    runner_source = _harness(signature, arity)
    (folder / "bench.cpp").write_text(runner_source, encoding="utf-8")
    start = time.monotonic_ns()
    checked([cxc, *FLAGS, "-c", "bench.cpp", "-o", "bench.o"])
    compile_ns = {"harness": time.monotonic_ns() - start}
    binaries = {}
    for v in _VARIANTS:
        start = time.monotonic_ns()
        binaries[v] = folder / v / ("bench.exe" if os.name == "nt" else "bench")
        checked([cxc, *FLAGS, f"{v}/unit.cpp", "bench.o", "-o", binaries[v]])
        compile_ns[v] = time.monotonic_ns() - start
    pinned = {v: digest(exe) for v, exe in binaries.items()}
    checksum = sum(values) * (_CALLS // len(values))

    def measure(v):
        output = checked([binaries[v]]).split()
        if len(output) != 2 or not output[0].isdigit() or int(output[0]) <= 0 or output[1] != str(checksum):
            raise _Reject("failed", "invalid timing or different benchmark output")
        return int(output[0])

    for v in _VARIANTS:
        measure(v)  # warm both before recording
    samples = []
    for index in range(8):
        order = _VARIANTS if index % 2 == 0 else _VARIANTS[::-1]
        samples.append({"order": list(order), **{v: measure(v) for v in order}})
    if pinned != {v: digest(exe) for v, exe in binaries.items()}:
        raise _Reject("stale", "benchmark binaries changed")
    result = _decision(samples, threshold)
    if pinned["original"] == pinned["candidate"]:
        result.update(decision="original", reason="identical executable bytes")
    return {"samplesNs": samples, "compileNs": compile_ns, "callsPerSample": _CALLS,
            "binaryDigests": pinned, "harnessDigest": digest(runner_source.encode()),
            "checksum": checksum, **result}


def _evaluate(root, row, cxc, folder, candidate, optimize, tools, policy, report):
    start = time.monotonic_ns()
    threshold = policy.get("min_speedup_percent", 5)
    if type(threshold) is not int or not 0 <= threshold <= 100:
        raise _Reject("blocked", "min_speedup_percent must be an integer from 0 to 100")
    binding = row.get("binding", {})
    if not isinstance(binding.get("source"), str) or not binding.get("symbol"):
        raise _Reject("unsupported", "a source and symbol binding are required")
    if "cpp2" in binding or binding.get("defines") or binding.get("includes"):
        raise _Reject("unsupported", "transforms require standalone C++ without macro or include overrides")
    sources = [_source(root, p) for p in (binding["source"], candidate)]
    if "candidate" in binding and inside(root, binding["candidate"]) != sources[1]:
        raise _Reject("stale", "candidate path differs from this obligation's binding")
    paths = {"cxc": cxc, "lean": Path(tools["lean"]), "lake": Path(tools["lake"])}
    sdk = cxc.parent.parent
    paths["inventory"] = sdk / "share/cxc/sdk.json"
    paths["frontend"] = inside(sdk, json.loads(paths["inventory"].read_bytes()).get("frontend"))
    for filename in ("transform.py", "extract.py", "kernel.py", "Checker.lean", "runner.py", "evidence.py"):
        paths[filename] = Path(__file__).with_name(filename)
    paths.update(zip(_VARIANTS, sources))
    pins = {k: digest(p) for k, p in paths.items()}

    def unchanged():
        try:
            for k, path in paths.items():
                if pins[k] != digest(path) or (k in _VARIANTS and path.resolve() != path):
                    raise _Reject("stale", f"{k} changed during verification")
            for v in _VARIANTS:
                if digest(folder / v / "unit.cpp") != pins[v]:
                    raise _Reject("stale", f"{v} snapshot changed during verification")
        except OSError as exc:
            raise _Reject("stale", "transform input disappeared during verification") from exc

    target = runner.run([cxc, "-dumpmachine"], folder)
    if target.returncode or not target.stdout.strip():
        raise _Reject("error", "CXC did not identify its target")
    instance = {"format": "cx-formal-u8-transform/1", "obligation": row,
                "candidate": sources[1].relative_to(root).as_posix(),
                "digests": pins, "flags": FLAGS.copy(), "target": target.stdout.strip(),
                "host": platform.platform(), "processor": platform.processor() or platform.machine(),
                "machineDigest": digest(platform.node().encode()),
                "relation": "equal return byte for every unsigned char input, no side effects"}
    report["instance"] = instance
    irs = []
    for v, path in zip(_VARIANTS, sources):
        unit = folder / v
        unit.mkdir()
        (unit / "unit.cpp").write_bytes(path.read_bytes())
        if digest(unit / "unit.cpp") != pins[v]:
            raise _Reject("stale", f"{v} changed before extraction")
        scratch = unit / "extract"
        scratch.mkdir()
        try:
            ir = extract(unit, {"source": "unit.cpp", "symbol": binding["symbol"],
                                "spec": binding.get("spec", "u8")}, cxc, scratch)
        except ValueError as exc:
            raise _Reject("unsupported", f"{v} extraction failed: {exc}") from exc
        if ir["sourceSha256"] != pins[v] or ir["compilerSha256"] != pins["cxc"] or ir["flags"] != FLAGS:
            raise _Reject("stale", f"{v} extraction does not match pinned inputs")
        if not ir.get("ok"):
            if ir.get("counterexample"):
                problem = ir["counterexample"]
                report["counterexample"] = {**problem, "location": {**problem["location"],
                                              "file": path.relative_to(root).as_posix()}}
            status = "failed" if "counterexample" in report else "unsupported"
            reason = report.get("counterexample", {}).get("reason", "unsupported translation unit")
            raise _Reject(status, f"{v} extraction failed: {reason}")
        if ir["kind"] != "u8" or ir["resultType"] != "u8" or len(ir["parameters"]) not in (1, 2):
            raise _Reject("unsupported", "expected a pure u8 function of one or two u8 arguments")
        irs.append(ir)
    if irs[0]["signature"] != irs[1]["signature"]:
        raise _Reject("unsupported", "replacement signature differs")
    arity = len(irs[0]["parameters"])
    left, right = map(rows, irs)
    if len(left) != 256 ** arity or len(right) != len(left):
        raise _Reject("error", "incomplete differential domain")
    instance.update(signature=irs[0]["signature"], inputCount=len(left),
                    irDigests={v: ir["digest"] for v, ir in zip(_VARIANTS, irs)})
    report["bindingDigest"] = key("transform-binding", instance=instance)
    if left != right:
        i = next(i for i, (x, y) in enumerate(zip(left, right)) if x != y)
        inputs = {p["name"]: n for p, n in zip(irs[0]["parameters"], i.to_bytes(arity, "big"))}
        report["counterexample"] = {"inputs": inputs, "kind": "transform",
                                    "expected": left[i], "actual": right[i],
                                    "location": {**irs[1]["location"], "file": instance["candidate"]},
                                    "reason": "different return byte"}
        raise _Reject("failed", "candidate disagrees with original")

    result, generated = _prove(irs, "ab"[:arity], tools, policy)
    report.update(statement=generated["statement"], axioms=result["axioms"],
                  proofDigest=key("transform-proof", binding=report["bindingDigest"], lean=generated, policy=policy))
    unchanged()
    if result["status"] != "passed":
        report.update(status=result["status"], diagnostics=result["diagnostics"])
        return
    report["verificationNs"] = time.monotonic_ns() - start
    if optimize:
        performance = _benchmark(folder, cxc, instance["signature"], arity, left, threshold)
        unchanged()
        report.update(performance=performance, decision=performance["decision"])
    runner.check_deadline()
    report.update(ok=True, status="passed", achieved="transform")


def evaluate(root: Path, row: dict, cxc: Path, work: Path, candidate: Path,
             optimize: bool, tools: dict, policy: dict) -> dict:
    report = {"ok": False, "status": "error", "achieved": "none", "decision": "original",
              "proofDigest": None, "bindingDigest": None, "diagnostics": [], "axioms": []}
    try:
        work.mkdir(parents=True, exist_ok=True)
        budget = runner.budget(policy.get("timeout_seconds", 120), memory_mb=policy.get("memory_mb"),
                               output_limit=policy.get("output_bytes"))
        with budget, tempfile.TemporaryDirectory(dir=work) as tmp:
            _evaluate(root.resolve(), deepcopy(row), cxc.resolve(strict=True), Path(tmp).resolve(),
                      candidate, optimize, tools.copy(), deepcopy(policy), report)
        return report
    except _Reject as exc:
        status, message = exc.status, str(exc)
    except (subprocess.TimeoutExpired, runner.OutputLimitError):
        status, message = "timeout", "transform time or output budget exhausted"
    except runner.IsolationError as exc:
        status, message = "blocked", str(exc)
    except (ConfigError, OSError, ValueError) as exc:
        status, message = "error", str(exc)
    report.pop("performance", None)
    report.update(ok=False, status=status, achieved="none", decision="original",
                  diagnostics=[{"code": _CODES[status], "message": message}])
    return report
