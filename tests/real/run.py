#!/usr/bin/env python3
"""Reproduce CX Linux builds from three pinned source archives in a new scratch tree.

All outputs and logs stay in --out. With --fetch the pinned upstream archives
are downloaded into --archives. The default mode requires local archives.
"""

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import sqlite3
import statistics
import subprocess
import sys
import tarfile
import tempfile
import time
import tomllib
from urllib.request import urlopen

HERE = Path(__file__).resolve().parent
PINS = {
    "cppgm": (
        "vishvananda/cppgm",
        "4ce048f93c9e00461b22ef3942136948da35275e",
        "247496d7ea5c8cf69de249e6dbffabdeea98be6c39cc7146c920190fd363ba62",
    ),
    "openlara": (
        "XProger/OpenLara",
        "3b268ca4bf986c380f44a26ffd9218bf6d376249",
        "ad9b3b2616191b19c4a65b4b926a4e061d553b22ef11e6f8d9ad85680a26d4a9",
    ),
    "fmt": (
        "fmtlib/fmt",
        "123913715afeb8a437e6388b4473fcc4753e1c9a",
        "95f89f1eb3b53478417185afc0b7e3d40ec889687af86e890da20068534d29f7",
    ),
}


def sha(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def source(name, output):
    repo, rev, digest = PINS[name]
    blob = args.archives / (name + ".tar.gz")
    if args.fetch and not blob.exists():
        with tempfile.TemporaryDirectory(dir=args.archives) as tmp:
            partial = Path(tmp) / "archive"
            with urlopen(f"https://codeload.github.com/{repo}/tar.gz/{rev}", timeout=120) as response:
                with partial.open("wb") as f:
                    shutil.copyfileobj(response, f)
            if sha(partial) != digest:
                raise ValueError(f"unexpected bytes for {repo} at {rev}")
            partial.rename(blob)
    if sha(blob) != digest:
        raise ValueError(f"digest mismatch for {blob}")
    output.mkdir(parents=True)
    with tarfile.open(blob) as archive:
        archive.extractall(output, filter="data")
    (root,) = output.iterdir()
    if root.is_symlink() or not root.is_dir() or not root.name.endswith(rev):
        raise ValueError(f"unexpected checkout layout in {blob}")
    return root


def execute(label, cmd, cwd):
    start = time.monotonic()
    response = subprocess.run(
        cmd,
        cwd=cwd,
        capture_output=True,
        timeout=3600,
        env={**os.environ, "NO_COLOR": "1", "CX_TIMINGS": "1"},
    )
    elapsed = time.monotonic() - start
    (run / (label + ".out")).write_bytes(response.stdout)
    (run / (label + ".log")).write_bytes(response.stderr)
    if response.returncode:
        print((response.stdout[-800:] + response.stderr[-1400:]).decode(errors="replace"), file=sys.stderr)
        response.check_returncode()
    print(f"{label:<24} {elapsed:8.3f} s", flush=True)
    return response.stdout.decode(errors="replace"), elapsed


def time_build(root, label, *flags):
    cmd = [args.cx, "build", "-j", str(args.jobs), *flags]
    paths, elapsed = execute(label, cmd, root)
    db = sqlite3.connect((root / ".cx/cache.sqlite3").as_uri() + "?mode=ro", uri=True)
    try:
        snapshot = json.loads(
            db.execute("SELECT value FROM records WHERE key='snapshot/build'").fetchone()[0]
        )
    finally:
        db.close()
    result = {k: snapshot[k] for k in ("compiled", "cached", "compiler", "timings")}
    result["seconds"] = elapsed
    links = snapshot.get("linkDetails", {})
    if links:
        result["linkStatus"] = {name: entry["status"] for name, entry in links.items()}
        result["linkTaskSeconds"] = sum(link["microseconds"] for link in links.values()) / 1_000_000
    binaries = [Path(p) for p in paths.splitlines()]
    if not binaries or not all(p.is_file() and p.resolve().is_relative_to(root / ".cx") for p in binaries):
        raise RuntimeError(f"missing programs for {label}")
    return result, binaries


def check_cases(root, label, binaries):
    for program in binaries:
        shutil.copy2(program, root / "dev" / program.name)
    wrapper = [
        "bwrap",
        "--unshare-net",
        "--die-with-parent",
        "--ro-bind",
        "/usr",
        "/usr",
        "--symlink",
        "usr/bin",
        "/bin",
        "--symlink",
        "usr/lib",
        "/lib",
        "--symlink",
        "usr/lib",
        "/lib64",
        "--ro-bind",
        "/etc",
        "/etc",
        "--proc",
        "/proc",
        "--dev",
        "/dev",
        "--tmpfs",
        "/tmp",
        "--clearenv",
        "--setenv",
        "HOME",
        "/tmp",
        "--setenv",
        "PATH",
        "/usr/bin:/bin",
        "--bind",
        root,
        root,
        "--chdir",
        root,
    ]
    counts = []
    for n in range(1, 9):
        command = [*wrapper, "make", "-j", str(args.jobs), "-C", f"pa{n}", "TEST_DEPS=", "test"]
        text, _ = execute(f"{label}-pa{n}", command, root)
        tests = re.findall(r"(PASS|FAIL) \((\d+)/(\d+)\)", text)
        if not tests or any(state != "PASS" or a != b for state, a, b in tests):
            raise RuntimeError(f"unexpected upstream result in pa{n}")
        counts.extend(int(a) for _, a, _ in tests)
    if counts != [67, 42, 21, 125, 341, 264, 267, 278, 3]:
        raise ValueError(f"unexpected upstream test set {counts}")
    return counts


def edits(checkout, initial_hashes, count):
    # Change emitted machine code, not just a comment. Every input is new in
    # this fresh tree, every undo must restore the complete original program set.
    trials = []
    file = checkout / "dev/pptoken.cpp"
    original = file.read_bytes()
    for n in range(count):
        probe = f'\nextern "C" unsigned cx_build_probe() {{return {100000 + n}u;}}\n'.encode()
        try:
            file.write_bytes(original + probe)
            one, products = time_build(checkout, f"edit-{n}", "--workspace", "--allow-tools")
            hashes = {p.name: sha(p) for p in products}
            if one["compiled"] != 1 or [k for k in hashes if hashes[k] != initial_hashes[k]] != ["pptoken"]:
                raise RuntimeError(f"expected exactly one changed program on edit {n}")
        finally:
            file.write_bytes(original)
        back, restored = time_build(checkout, f"undo-{n}", "--workspace", "--allow-tools")
        if back["compiled"] or {p.name: sha(p) for p in restored} != initial_hashes:
            raise RuntimeError("restoration changed the program set")
        if "linkStatus" in one and (
            list(one["linkStatus"].values()).count("linked") != 1
            or list(back["linkStatus"].values()).count("restored") != 1
        ):
            raise RuntimeError("unexpected link work during edit/undo")
        trials.append(dict(edit=one, undo=back))
    return trials


def cppgm():
    checkout = source("cppgm", run / "candidate")
    overlay = [sys.executable, HERE / "cppgm_overlay.py", checkout]
    if not args.no_pch:
        overlay.append("--precompile")
    execute("overlay", overlay, checkout)
    steps = {}
    names = sorted(tomllib.loads((checkout / "cx.toml").read_text())["workspace"]["members"])

    def make_reference():
        upstream = source("cppgm", run / "make")
        _, duration = execute(
            "upstream-build", ["make", "-C", "dev", "-j", str(args.jobs), *names], upstream
        )
        products = [upstream / "dev" / name for name in names]
        return check_cases(source("cppgm", run / "reference"), "make", products), duration

    if args.make_first:
        reference, duration = make_reference()

    def build(label):
        steps[label], products = time_build(checkout, label, "--workspace", "--allow-tools")
        if len(products) != 9:
            raise RuntimeError("missing cppgm programs")
        return products

    binaries = build("cold")
    initial_hashes = {p.name: sha(p) for p in binaries}
    if sorted(initial_hashes) != names:
        raise RuntimeError("the two builds selected different executables")
    for i in range(3):
        build(f"warm{i}")
    edit = checkout / "dev/pptoken.cpp"
    old = edit.read_bytes()
    try:
        edit.write_bytes(old + b'\nstatic_assert(sizeof(int)>=2, "incremental test");\n')
        build("one")
    finally:
        edit.write_bytes(old)
    binaries = build("restore")
    if {p.name: sha(p) for p in binaries} != initial_hashes:
        raise RuntimeError("restored programs differ from cold outputs")
    if [record["compiled"] for record in steps.values()] != [562, 0, 0, 0, 1, 0]:
        raise RuntimeError("unexpected incremental work")
    measured = edits(checkout, initial_hashes, args.trials)
    tests = check_cases(source("cppgm", run / "validate"), "cx", binaries)
    result = dict(
        steps=steps,
        realEdits=measured,
        editMedianSeconds=statistics.median(i["edit"]["seconds"] for i in measured),
        undoMedianSeconds=statistics.median(i["undo"]["seconds"] for i in measured),
        groupedPCH=not args.no_pch,
        sha256=initial_hashes,
        upstreamCounts=tests,
        warmMedianSeconds=statistics.median(steps[f"warm{i}"]["seconds"] for i in range(3)),
    )
    if args.make_baseline:
        if not args.make_first:
            reference, duration = make_reference()
        result["buildOrder"] = ["make", "cx"] if args.make_first else ["cx", "make"]
        if reference != tests:
            raise RuntimeError("test sets differ")
        result["makeSeconds"] = duration
        result["makeCounts"] = reference
    return result


def openlara():
    reference = source("openlara", run / "upstream")
    _, duration = execute("upstream-build", ["bash", "build.sh"], reference / "src/platform/nix")
    original = reference / "bin/OpenLara"
    checkout = source("openlara", run / "candidate")
    shutil.copyfile(HERE / "openlara.toml", checkout / "cx.toml")
    cold, (program,) = time_build(checkout, "cold")
    hot, _ = time_build(checkout, "warm")

    def libraries(program):
        text = subprocess.check_output(
            ["readelf", "-d", program], text=True, env={**os.environ, "LC_ALL": "C"}
        )
        return re.findall(r"\(NEEDED\).*?\[(.*?)\]", text)

    if cold["compiled"] != 4 or hot["cached"] != 4 or hot["compiled"]:
        raise RuntimeError("unexpected OpenLara cache behavior")
    if sha(original) != sha(program) or libraries(original) != libraries(program):
        raise RuntimeError("ELF comparison failed")
    return dict(
        cold=cold,
        warm=hot,
        upstreamSeconds=duration,
        sha256=sha(program),
        libraries=libraries(program),
        scope="compile, link, ELF comparison only",
    )


def fmt():
    checkout = source("fmt", run / "upstream")
    build, out = run / "build", run / "migrated"
    query = build / ".cmake/api/v1/query/client-cx"
    query.mkdir(parents=True)
    kinds = {"codemodel": 2, "cache": 2, "cmakeFiles": 1, "toolchains": 1}
    (query / "query.json").write_text(
        json.dumps({"requests": [{"kind": kind, "version": v} for kind, v in kinds.items()]})
    )
    execute(
        "configure",
        [
            "cmake",
            "-S",
            checkout,
            "-B",
            build,
            "-G",
            "Ninja",
            "-DCMAKE_BUILD_TYPE=Debug",
            "-DFMT_TEST=ON",
            "-DFMT_DOC=OFF",
            "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON",
        ],
        checkout,
    )
    execute(
        "upstream-build",
        ["cmake", "--build", build, "--parallel", str(args.jobs), "--target", "args-test", "format-test"],
        checkout,
    )
    execute(
        "ctest",
        [
            "ctest",
            "--test-dir",
            build,
            "-R",
            "^(args|format)-test$",
            "--no-tests=error",
            "--output-on-failure",
        ],
        checkout,
    )
    inventory, _ = execute(
        "ctest-inventory", ["ctest", "--test-dir", build, "--show-only=json-v1"], checkout
    )
    (build / "ctest.json").write_text(inventory)
    data, _ = execute(
        "migration",
        [
            args.cx,
            "migrate",
            "cmake",
            "--from-build",
            build,
            "--target",
            "args-test",
            "--target",
            "format-test",
            "--out",
            out,
            "--version-of-project",
            "11.1.4",
            "--json",
        ],
        checkout,
    )
    migration = json.loads(data)
    if sorted(migration["tests"]) != ["args-test", "format-test"]:
        # Some CMake versions give target aliases a prefix. Check the actual CTest names too.
        if not all(name in json.dumps(migration["tests"]) for name in ("args-test", "format-test")):
            raise ValueError("expected both CTest cases in the migrated plan")
    execute(
        "verify",
        [
            args.cx,
            "migrate",
            "verify",
            out,
            "--allow-build",
            "--allow-tests",
            "--from-build",
            build,
            "-j",
            str(args.jobs),
        ],
        checkout,
    )
    text, duration = execute(
        "test",
        [args.cx, "test", "--workspace", "--locked", "--offline", "-j", str(args.jobs), "--json"],
        out,
    )
    tests = json.loads(text)
    if tests["passed"] != 2 or tests["failed"] or tests["skipped"]:
        raise ValueError("missing fmt checks")
    return dict(
        targets=sorted(migration["origins"]),
        inputs=len(migration["inputs"]),
        tests=sorted(tests["cases"]),
        testSeconds=duration,
    )


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("name", choices=sorted(PINS))
    parser.add_argument("--archives", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--cx", type=Path, default=HERE.parents[1] / "bin/cx")
    parser.add_argument("-j", "--jobs", type=int, default=8)
    parser.add_argument("--fetch", action="store_true")
    parser.add_argument("--no-pch", action="store_true")
    parser.add_argument("--trials", type=int, default=5, choices=range(1, 31), metavar="1..30")
    parser.add_argument(
        "--make-baseline", action="store_true", help="also build cppgm with its upstream Makefile"
    )
    parser.add_argument(
        "--make-first",
        action="store_true",
        help="run the cppgm Make baseline before CX (implies --make-baseline)",
    )
    args = parser.parse_args()
    if args.make_first:
        if args.name != "cppgm":
            parser.error("--make-first applies only to cppgm")
        args.make_baseline = True
    if not 1 <= args.jobs <= 64:
        parser.error("jobs must be in 1..64")
    args.cx = args.cx.resolve(strict=True)
    args.archives = args.archives.absolute()
    if args.fetch:
        args.archives.mkdir(parents=True, exist_ok=True)
    run = args.out.absolute()
    run.mkdir(parents=True, exist_ok=False)
    paths = {"fmt": fmt, "cppgm": cppgm, "openlara": openlara}
    record = dict(
        project=args.name, pin=PINS[args.name], jobs=args.jobs, cx=sha(args.cx), result=paths[args.name]()
    )
    (run / "result.json").write_text(json.dumps(record, indent=2) + "\n")
    print(run / "result.json")
