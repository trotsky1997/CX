#!/usr/bin/env python3
"""Correctness checks and paired warm-build timings for depfile reconstruction."""
from argparse import ArgumentParser
import hashlib
import json
import os
import shutil
from pathlib import Path
import statistics
import subprocess
import tempfile
import time
try:
    import resource
except ImportError:  # Windows has no getrusage.
    resource = None


def child_cpu():
    if resource is None:
        return None
    usage = resource.getrusage(resource.RUSAGE_CHILDREN)
    return (usage.ru_utime + usage.ru_stime) * 1000


def require(ok, detail):
    if not ok:
        raise RuntimeError(str(detail))


def setup(root, units, headers, layout):
    src = root / "src"
    inc = src / "inc"
    inc.mkdir(parents=True)
    items = []
    for i in range(headers):
        name = f"part_{i:04d}.hpp"
        (inc / name).write_text(f"#pragma once\ninline constexpr int value_{i} = {i};\n")
        items.append(f'#include "inc/{name}"\n')
    prelude = ('#pragma once\n#if __has_include("override.hpp")\n'
               '#include "override.hpp"\n#else\ninline constexpr int option = 0;\n#endif\n')
    if layout == "stl":
        prelude += "#include <string>\n#include <vector>\n#include <algorithm>\n"
    (src / "all.hpp").write_text(prelude + "".join(items))
    files = []
    for i in range(units):
        local = f"private_{i:03d}.hpp"
        if layout == "shared":
            body = '#include "all.hpp"\n'
        else:
            (src / local).write_text("#pragma once\n" + (prelude if layout == "unique" else ""))
            body = f'#include "{local}"\n'
            if layout == "unique":
                body += "".join(items[i % headers:] + items[:i % headers])
            else:
                body += '#include "all.hpp"\n'
        name = "main" if not i else f"unit_{i}"
        body += f"int {name}() {{return option + value_0;}}\n"
        file = f"src/unit_{i:03d}.cpp"
        (root / file).write_text(body)
        files.append(file)
    (root / "cx.toml").write_text('[package]\nname = "inputs"\n[native]\nkind = "app"\n'
                                  'sources = ' + json.dumps(files) + "\n")


def invoke(root, cx, jobs, reuse, command="check", status=0):
    flags = ["--locked", "-j", str(jobs)] if command != "lock" else []
    argv = [str(cx), command, "--offline", "--json", *flags]
    env = dict(os.environ, CX_DEPENDENCY_BLOCKS="1" if reuse else "0", NO_COLOR="1")
    cpu = child_cpu()
    start = time.perf_counter_ns()
    result = subprocess.run(argv, cwd=root, env=env, capture_output=True, timeout=420)
    elapsed = (time.perf_counter_ns() - start) / 1e6
    require(result.returncode == status,
            f"{argv}\n{result.stdout[-1300:]!r}\n{result.stderr[-900:]!r}")
    data = json.loads(result.stdout)
    if cpu is not None:
        data["cpuMs"] = child_cpu() - cpu
    data["wallMs"] = elapsed
    return data


def keys(report):
    return {u["label"]: u["key"] for u in report["units"]}


def measure(report):
    t = report["timings"]
    cpu = {"cpuMs": report["cpuMs"]} if "cpuMs" in report else {}
    return {**cpu, "wallMs": report["wallMs"], "buildMs": t["buildUs"] / 1000,
            "pipelineMs": t["pipelineMs"], "digestHits": t["digestHits"],
            "reads": t["hashed"], "compiled": report["compiled"],
            "blockHits": t.get("dependencyBlockHits", 0),
            "blockMisses": t.get("dependencyBlockMisses", 0),
            "reusedRecords": t.get("reusedInputRecords", 0)}


def trial(opt, root):
    before = opt.before or opt.cx
    setup(root, opt.units, opt.headers, opt.layout)
    # An explicitly supplied baseline runs its own algorithm, which also
    # allows comparing revisions that both support dependency blocks.
    baseline_reuse = opt.before is not None
    invoke(root, before, opt.jobs, baseline_reuse, command="lock")
    prior = (root / "cx.lock").read_bytes()
    cold = invoke(root, before, opt.jobs, baseline_reuse)
    expected = keys(cold)
    require(len(expected) == opt.units, "wrong unit count")
    samples = []
    # Warm both managers. Alternate order to reduce time drift on a busy host.
    for run in range(-1, opt.pairs):
        pair = {}
        for reuse in ([False, True] if run % 2 == 0 else [True, False]):
            data = invoke(root, opt.cx if reuse else before, opt.jobs, reuse or baseline_reuse)
            require(keys(data) == expected and data["compiled"] == 0 and
                    data["cached"] == opt.units, "a warm build changed a key or compiled a unit")
            pair["candidate" if reuse else "baseline"] = measure(data)
        if run >= 0:
            samples.append(pair)
    require((root / "cx.lock").read_bytes() == prior, "the dependency lock changed")
    if opt.layout != "unique" and opt.headers >= 100 and opt.units >= 4:
        require(any(s["candidate"]["reusedRecords"] > 0 for s in samples), "nothing reused")
    summary = {}
    metrics = ["wallMs", "buildMs", "pipelineMs"]
    if "cpuMs" in cold:
        metrics.append("cpuMs")
    for metric in metrics:
        base = [s["baseline"][metric] for s in samples]
        candidate = [s["candidate"][metric] for s in samples]
        ratios = [a / b for a, b in zip(base, candidate) if b > 0]
        summary[metric] = {"baseline": statistics.median(base),
                           "candidate": statistics.median(candidate),
                           "pairedSpeedup": statistics.median(ratios) if ratios else None,
                           "fasterPairs": sum(a > b for a, b in zip(base, candidate))}
    return {"format": "cx-input-reuse/1", "host": cold["host"], "jobs": opt.jobs,
            "units": opt.units, "headers": opt.headers, "layout": opt.layout,
            "pairs": opt.pairs, "baselineSha256": hashlib.sha256(before.read_bytes()).hexdigest(),
            "candidateSha256": hashlib.sha256(opt.cx.read_bytes()).hexdigest(),
            "compiler": cold["compiler"], "sameKeys": True, "summary": summary,
            "samples": samples}


def wire_probe(cx, root):
    # Keep every compiler artifact under the disposable test folder.
    source = Path(__file__).resolve().parents[1]
    for name in ("src/dependency_blocks.hpp", "tests/dependency_blocks.cpp"):
        (root / name).parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(source / name, root / name)
    result = subprocess.run([str(cx), "run", "tests/dependency_blocks.cpp", "--offline",
                             "-j", "1", "--json"], cwd=root, capture_output=True, timeout=300)
    require(result.returncode == 0, f"{result.stdout[-1200:]!r}\n{result.stderr[-800:]!r}")
    require(json.loads(result.stdout)["stdout"].strip() == "verified dependency block bytes",
            "the direct byte comparison failed")


def invalidation(cx, root):
    setup(root, 6, 115, "shared")
    invoke(root, cx, 1, True, command="lock")

    def rebuild():
        a = invoke(root, cx, 1, True)
        b = invoke(root, cx, 1, False)
        require(keys(a) == keys(b) and b["compiled"] == 0, "control key differs after an edit")
        return keys(a)

    original = rebuild()
    candidate = root / "src/override.hpp"
    candidate.write_text("inline constexpr int option = 5;\n")
    shadow = rebuild()
    require(all(shadow[k] != original[k] for k in shadow), "negative lookup was stale")
    header = root / "src/inc/part_0000.hpp"
    stamp = header.stat()
    old = header.read_bytes()
    header.write_bytes(old.replace(b" = 0;", b" = 7;"))
    os.utime(header, ns=(stamp.st_atime_ns, stamp.st_mtime_ns))
    changed = rebuild()
    require(all(shadow[k] != changed[k] for k in shadow), "same-size edit was not detected")
    header.unlink()
    failed = invoke(root, cx, 1, True, status=1)
    require(failed["error"]["code"] == "compiler", "a missing input became a cache hit")
    header.write_bytes(old)
    candidate.unlink()
    require(rebuild() == original, "restored closure differs from the original")
    unit = root / "src/unit_002.cpp"
    unit.write_text(unit.read_text() + "\n// one edit\n")
    edited = rebuild()
    require(sum(original[k] != edited[k] for k in original) == 1,
            "a private edit affected sibling keys")


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("--cx", type=Path, required=True, help="optimized CX executable")
    parser.add_argument("--before", type=Path, help="optional unmodified baseline executable")
    parser.add_argument("--tmp", type=Path, required=True)
    parser.add_argument("--layout", choices=["shared", "personal", "unique", "stl"],
                        default="shared")
    parser.add_argument("--units", type=int, default=8)
    parser.add_argument("--headers", type=int, default=120)
    parser.add_argument("--pairs", type=int, default=1)
    parser.add_argument("--jobs", type=int, default=1)
    parser.add_argument("--out", type=Path)
    parser.add_argument("--timing-only", action="store_true", help="skip the invalidation suite")
    opt = parser.parse_args()
    if min(opt.units, opt.headers, opt.jobs, opt.pairs) < 1:
        parser.error("counts must be positive")
    opt.cx = opt.cx.resolve(strict=True)
    if opt.before:
        opt.before = opt.before.resolve(strict=True)
    opt.tmp.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=opt.tmp, prefix="dep blocks ") as tmp:
        report = trial(opt, Path(tmp) / "bench")
        if not opt.timing_only:
            invalidation(opt.cx, Path(tmp) / "changes")
            wire_probe(opt.cx, Path(tmp) / "wire")
        report["invalidationChecks"] = not opt.timing_only
    if opt.out:
        opt.out.write_text(json.dumps(report, indent=2) + "\n", encoding="utf8")
    print(json.dumps({"summary": report["summary"], "first": report["samples"][0]}))


if __name__ == "__main__":
    main()
