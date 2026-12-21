#!/usr/bin/env python3
"""Alternate two CX build configurations in one path with independent local state.

A full clean rebuild checks keys and bytes for each edited state. Neither
a successful exit alone nor a different project directory is a control.
"""

import argparse
import hashlib
import json
import math
import os
from pathlib import Path
import statistics
import subprocess
import tempfile
import time


def require(ok, detail):
    if not ok:
        raise RuntimeError(str(detail)[-1600:])


def digest(path):
    with path.open("rb") as inp:
        return hashlib.file_digest(inp, "sha256").hexdigest()


def stable(value):
    return hashlib.sha256(json.dumps(value, sort_keys=True, separators=(",", ":")).encode()).hexdigest()


def write(path, value):
    if not path.exists() or path.read_bytes() != value.encode():
        path.write_bytes(value.encode())


def project(root, units, headers, layout):
    src = root / "src"
    include = src / "include"
    include.mkdir(parents=True)
    paths = [f"src/unit_{i:04d}.cpp" for i in range(units)]
    write(root / "cx.toml", '[package]\nname = "parallel"\n[native]\nkind = "app"\nsources = ' +
          json.dumps(paths) + "\n")
    names = []
    for i in range(headers):
        name = f"value_{i:04d}.hpp"
        write(include / name, f"#pragma once\ninline constexpr int value_{i} = {i};\n")
        names.append(f'#include "include/{name}"\n')
    write(src / "row.hpp", "#pragma once\n" + "".join(names))
    write(src / "options.hpp", "#pragma once\ninline constexpr int shared = 0;\n")
    declarations = "".join(f"int read_{i}();\n" for i in range(1, units))
    calls = "".join(f" + read_{i}()" for i in range(1, units))
    for i in range(units):
        start = i % headers
        before = '#include "options.hpp"\n'
        if layout == "unique":
            before += "".join(names[start:] + names[:start])
        else:
            before += '#include "row.hpp"\n'
        code = (declarations + "int main() { return value_0 + shared" + calls + "; }\n" if not i else
                f"int read_{i}() {{ return value_0 + shared; }}\n")
        write(root / paths[i], before + code)
    single = root / paths[-1]
    private = single.read_text()
    common = src / "options.hpp"

    def edit(one, all_files):
        write(single, private.replace("+ shared;", f"+ shared + {one};") if one else private)
        write(common, f"#pragma once\ninline constexpr int shared = {all_files};\n")
        return units * all_files + one

    return edit


def invoke(opt, cx, root, args, reuse):
    cmd = [cx, *args, "--json", "--offline"]
    env = dict(os.environ, CX_DEPENDENCY_BLOCKS=str(int(reuse)), NO_COLOR="1",
               SOURCE_DATE_EPOCH="1700000000", CX_MODULE_CACHE="off")
    for k in ("CX_CACHE", "CX_REMOTE_CACHE", "CX_CACHE_URL"):
        env.pop(k, None)
    with tempfile.TemporaryFile() as out, tempfile.TemporaryFile() as err:
        start = time.perf_counter_ns()
        with subprocess.Popen(cmd, cwd=root, env=env, stdout=out, stderr=err) as proc:
            if hasattr(os, "wait4"):
                _, code, usage = os.wait4(proc.pid, 0)
                proc.returncode = os.waitstatus_to_exitcode(code)
                peak = usage.ru_maxrss
                cpu = (usage.ru_utime + usage.ru_stime) * 1e3
            else:
                proc.wait(timeout=1200)
                peak = cpu = None
        elapsed = (time.perf_counter_ns() - start) / 1e6
        out.seek(0)
        err.seek(0)
        require(not proc.returncode, (cmd, err.read()[-1000:]))
        data = json.load(out)
    return data, {"wallMs": elapsed, "cpuMs": cpu, "maxProcessRSSKiB": peak}


def build(opt, root, cx, reuse, expected, compiled):
    args = ["build", "--locked", "-j", str(opt.jobs)]
    if opt.release:
        args.append("--release")
    data, row = invoke(opt, cx, root, args, reuse)
    who = data["compiler"]
    require(data["compiled"] == compiled and data["cached"] == opt.units - compiled,
            ("invalidated the wrong units", row, data["compiled"], compiled))
    (program,) = data["outputs"].values()
    (link,) = data["linkDetails"].values()
    binary = Path(program).resolve(strict=True)
    require(binary.is_relative_to((root / ".cx").resolve()), "unexpected output location")
    sha = digest(binary)
    require(sha == link["outputSha256"], "wrong executable digest")
    ran = subprocess.run([binary], cwd=root, timeout=30, capture_output=True)
    require(ran.returncode == expected, ("wrong output", ran.returncode, expected, ran.stderr[-400:]))
    graph = sorted((u["label"], u["key"], digest(Path(u["object"]))) for u in data["units"])
    require(len(graph) == opt.units and all(a and b for a, b, _ in graph), "missing keys")
    obj = stable(graph)
    dot = root / ".cx"
    footprint = sum(p.stat().st_size for p in dot.rglob("*") if p.is_file() and not p.is_symlink())
    info = data["timings"]
    row.update(compiled=data["compiled"], cached=data["cached"], link=link["status"],
               linkMs=link["microseconds"] / 1000, pipelineMs=info["pipelineMs"],
               taskMs=sum(u["microseconds"] for u in data["units"]) / 1000,
               inputMs=info["namespaceMs"], reportMs=info["reportMs"],
               blockHits=info.get("dependencyBlockHits", 0), reused=info.get("reusedInputRecords", 0),
               hashed=info["hashed"], localStateBytes=footprint, executableBytes=binary.stat().st_size,
               executableSha256=sha, keysAndObjectsSha256=obj, result=expected)
    return row, who, data["host"]


def sample_stats(xs):
    seq = sorted(xs)
    median = statistics.median(seq)
    return dict(median=median, p95=seq[math.ceil(0.95 * len(seq)) - 1],
                min=seq[0], max=seq[-1], mad=statistics.median(abs(x - median) for x in seq))


def aggregate(samples):
    measured = ("wallMs", "cpuMs", "maxProcessRSSKiB", "pipelineMs", "taskMs", "linkMs",
                "inputMs", "reportMs", "localStateBytes", "reused")
    result = {}
    for state in samples[0]["candidate"]:
        pairs = [(x["baseline"][state], x["candidate"][state]) for x in samples]
        fields = {}
        for metric in measured:
            base = [a[metric] for a, b in pairs]
            test = [b[metric] for a, b in pairs]
            if None in base + test:
                continue
            fields[metric] = {"baseline": sample_stats(base), "candidate": sample_stats(test)}
        ratios = [a["wallMs"] / b["wallMs"] for a, b in pairs]
        fields["pairedWallSpeedup"] = sample_stats(ratios)
        fields["candidateFaster"] = sum(r > 1 for r in ratios)
        result[state] = fields
    return result


def experiment(opt, root):
    edit = project(root, opt.units, opt.headers, opt.layout)
    cx0 = opt.before or opt.cx
    invoke(opt, cx0, root, ["lock"], False)
    lock = digest(root / "cx.lock")
    store = root / ".cx"
    # Rename whole private states inside the disposable fixture. No shell
    # cleanup commands and no touching the user's project or global caches.
    if store.exists():
        store.rename(root.parent / "lock-only")
    samples = []
    target = None
    compiler = None
    for n in range(opt.pairs):
        pair = {}
        for name in (["baseline", "candidate"] if n % 2 == 0 else ["candidate", "baseline"]):
            cx = cx0 if name == "baseline" else opt.cx
            reuse = bool(name == "candidate" or opt.before)
            runs = pair[name] = {}
            require(not store.exists(), "unexpected cache")
            for state, one, shared, compiled in [("cold", 0, 0, opt.units), ("warm", 0, 0, 0),
                                               ("privateEdit", 1, 0, 1),
                                               ("commonEdit", 1, 1, opt.units), ("undo", 0, 0, 0)]:
                expected = edit(one, shared)
                row, who, platform = build(opt, root, cx, reuse, expected, compiled)
                if compiler is None:
                    compiler, target = who, platform
                require(who == compiler and platform == target, "compiler or target changed")
                runs[state] = row
            store.rename(root.parent / f"{name}-{n}")
        # Rebuild both edits with no local state and all reuse disabled.
        # The cold baseline is the empty-state reference for the initial code.
        reference = {s: pair["baseline"]["cold"] for s in ("cold", "warm", "undo")}
        for state, shared in (("privateEdit", 0), ("commonEdit", 1)):
            reference[state], who, platform = build(opt, root, opt.cx, False,
                                                    edit(1, shared), opt.units)
            require(who == compiler and platform == target, "changed reference environment")
            store.rename(root.parent / f"{state}-{n}")
        for state, ref in reference.items():
            for name, rows in pair.items():
                for key in ("executableSha256", "keysAndObjectsSha256", "result"):
                    require(rows[state][key] == ref[key],
                            ("clean rebuild mismatch", name, state, key, rows[state][key], ref[key]))
        require(len({ref["executableSha256"] for ref in reference.values()}) == 3,
                "test edit did not change machine code")
        require(digest(root / "cx.lock") == lock, "dependency lock changed")
        pair["cleanChecks"] = {s: reference[s] for s in ("privateEdit", "commonEdit")}
        samples.append(pair)
        print("Matched clean builds in pair", n + 1, "of", opt.pairs, flush=True)
    safe = {k: compiler[k] for k in ("version", "family", "id") if k in compiler}
    return {"format": "cx.performance-matrix/1", "driverSha256": digest(opt.cx),
            "baselineSha256": digest(cx0), "compiler": safe, "host": target,
            "baseline": "independent driver" if opt.before else "CX_DEPENDENCY_BLOCKS=0",
            "candidate": "CX_DEPENDENCY_BLOCKS=1", "matrix": aggregate(samples),
            "pairs": opt.pairs, "layout": opt.layout, "jobs": opt.jobs, "headers": opt.headers,
            "units": opt.units, "release": opt.release, "matchedCleanBuilds": True,
            "lockUnchanged": True, "localCache": True, "filesystemCacheCleared": False,
            "samples": samples}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", required=True, type=Path)
    parser.add_argument("--before", type=Path)
    parser.add_argument("--tmp", required=True, type=Path)
    parser.add_argument("--out", required=True, type=Path)
    parser.add_argument("--layout", choices=["shared", "unique"], default="shared")
    parser.add_argument("--pairs", type=int, default=5)
    parser.add_argument("--units", type=int, default=8)
    parser.add_argument("--headers", type=int, default=120)
    parser.add_argument("--jobs", "-j", type=int, default=2)
    parser.add_argument("--release", action="store_true")
    args = parser.parse_args()
    if not (2 <= args.units <= 120 and min(args.pairs, args.headers, args.jobs) >= 1):
        parser.error("use 2 to 120 units and positive pair, header and job counts")
    args.cx = args.cx.resolve(strict=True)
    if args.before:
        args.before = args.before.resolve(strict=True)
    args.tmp.mkdir(exist_ok=True, parents=True)
    with tempfile.TemporaryDirectory(dir=args.tmp, prefix="performance matrix ") as d:
        root = Path(d) / "project"
        report = experiment(args, root)
    with args.out.open("x", encoding="utf8") as output:
        print(json.dumps(report, indent=2), file=output)


if __name__ == "__main__":
    main()
