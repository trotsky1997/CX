#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Check the Lean model, regenerate the corpus and optionally run native tests."""
import argparse
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile


HERE = Path(__file__).resolve().parent
TESTS = HERE.parents[1] / "tests"
MODULES = ("Lifetime", "Graph", "Boundary", "Output", "Exits", "Modules", "Cases")
ALLOWED = {"propext", "Quot.sound", "Classical.choice"}


def run(argv, env, timeout=300):
    proc = subprocess.run(list(map(str, argv)), cwd=HERE, env=env, capture_output=True, timeout=timeout)
    if proc.returncode:
        sys.stderr.buffer.write(proc.stdout)
        sys.stderr.buffer.write(proc.stderr)
        raise SystemExit(proc.returncode)
    return proc.stdout.decode("utf-8")


def prove(lean, work):
    env = dict(os.environ, LEAN_PATH=str(work), LEAN_NUM_THREADS="2")
    version = run([lean, "--version"], env).strip()
    pinned = (HERE / "lean-toolchain").read_text().strip().split(":v")[-1]
    if "version " + pinned + "," not in version:
        raise SystemExit(f"Expected Lean {pinned}, found {version}")
    check = [lean, "-j2", "-DwarningAsError=true"]
    names = []
    for module in MODULES:
        path = HERE / (module + ".lean")
        text = path.read_text(encoding="utf-8")
        scope = re.search(r"^namespace ([\w.]+)$", text, re.M)[1]
        names.extend(scope + "." + ident for ident in re.findall(r"^theorem (\w+)", text, re.M))
        run([*check, "-o", work / (module + ".olean"), path], env)
    query = work / "Dependencies.lean"
    query.write_text("import Cases\n" + "".join(f"#print axioms {name}\n" for name in names),
                     encoding="utf-8")
    dependencies = run([*check, query], env)
    allowed = set()
    for name in names:
        report = next((line for line in dependencies.splitlines() if line.startswith("'" + name + "' ")), "")
        if "does not depend on any axioms" in report:
            continue
        match = re.search(r"depends on axioms: \[(.*)\]", report)
        if not match:
            raise SystemExit("Missing kernel dependency report for " + name)
        required = set(match[1].split(", "))
        if required - ALLOWED:
            raise SystemExit(f"Unexpected proof dependency of {name}: {sorted(required - ALLOWED)}")
        allowed.update(required)
    generated = work / "generated"
    predictions = run([*check, "--run", HERE / "Cases.lean", generated], env)
    classes = dict(row.split() for row in predictions.splitlines())
    fixtures = TESTS / "cppfront_fixtures"
    files = {p.stem: p for group in ("initialization", "calls")
             for p in (fixtures / group).glob("*.cpp2")}
    files.update({"exit/" + p.stem: p for p in (fixtures / "exit").glob("*.cpp2")})
    files.update({"module/" + p.name: p for p in (fixtures / "module_calls").glob("*.cpp*")})
    # Paired module callers have the same stem in both languages.
    filenames = {k: k if k.startswith("module/") else k + ".cpp2" for k in files}
    emitted = {p.relative_to(generated).as_posix() for p in generated.rglob("*") if p.is_file()}
    if set(files) != set(classes) or set(filenames.values()) != emitted:
        raise SystemExit("Generated corpus does not match the fixture list")
    for key, filename in filenames.items():
        reference = files[key].read_bytes().replace(b"\r\n", b"\n")
        if (generated / filename).read_bytes().replace(b"\r\n", b"\n") != reference:
            raise SystemExit("Generated program differs from fixture " + filename)
    exits = {k.removeprefix("exit/"): v for k, v in classes.items() if k.startswith("exit/")}
    modules = {k.removeprefix("module/"): v for k, v in classes.items() if k.startswith("module/")}
    return {"lean": version, "theorems": len(names), "dependencies": sorted(allowed),
            "model": {k: v for k, v in classes.items() if "/" not in k},
            "exitModel": exits, "moduleModel": modules}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--lean", default="lean", help="pinned Lean executable")
    parser.add_argument("--work", type=Path, help="parent for isolated build and test directories")
    parser.add_argument("--proof-only", action="store_true", help="omit real cppfront and native tests")
    parser.add_argument("--exit-root", type=Path, help="compare a CX fork build against the exit model")
    parser.add_argument("--require-strict-init", action="store_true")
    parser.add_argument("--require-typed-calls", action="store_true")
    inputs = ("cx", "root", "cxc", "nm", "ar", "oracle_root", "strict_cxc", "baseline_cxc")
    for opt in inputs:
        parser.add_argument("--" + opt.replace("_", "-"), type=Path)
    args = parser.parse_args()
    if not args.proof_only and not (args.cx and args.root):
        parser.error("supply --cx and --root or request --proof-only")
    if args.proof_only and (args.exit_root or args.require_strict_init or args.require_typed_calls or
                            any(getattr(args, name) for name in inputs)):
        parser.error("--proof-only cannot check native options")
    if args.work:
        args.work.mkdir(exist_ok=True, parents=True)
    lean = str(Path(args.lean).resolve(strict=True)) if Path(args.lean).is_file() else args.lean
    with tempfile.TemporaryDirectory(dir=args.work, prefix="cppfront proof ") as tmp:
        work = Path(tmp).resolve()
        report = prove(lean, work)
        if not args.proof_only:
            command = [sys.executable, "-I", TESTS / "cppfront_interop.py", "--work", work]
            for name in inputs:
                path = getattr(args, name)
                if path:
                    command.extend(["--" + name.replace("_", "-"), path.resolve(strict=True)])
            if args.require_strict_init:
                command.append("--require-strict-init")
            if args.require_typed_calls:
                command.append("--require-typed-calls")
            native = json.loads(run(command, os.environ.copy(), timeout=1800))
            for case, expected in report["model"].items():
                observed = native["cases"][case]
                outcome = "ran" if expected == "accept" else expected
                if observed != outcome:
                    raise SystemExit(f"{case}: model expected {outcome}, compiler reported {observed}")
            report["native"] = native
            command = [sys.executable, "-I", TESTS / "cppfront_ownership.py", "--work", work,
                       "--cx", args.cx.resolve(strict=True), "--root", args.root.resolve(strict=True)]
            if args.exit_root:
                command.extend(["--exit-root", args.exit_root.resolve(strict=True)])
            env = os.environ.copy()
            if args.cxc:
                env["CX_CXC"] = str(args.cxc.resolve(strict=True))
            ownership = json.loads(run(command, env, timeout=1800))
            if ownership["exits"] != report["exitModel"]:
                raise SystemExit("exception classifications disagree with the Lean model")
            report["ownership"] = ownership
            command = [sys.executable, "-I", TESTS / "cppfront_modules.py", "--work", work,
                       "--cx", args.cx.resolve(strict=True), "--root", args.root.resolve(strict=True)]
            modules = json.loads(run(command, env, timeout=1800))
            if modules["cases"] != report["moduleModel"]:
                raise SystemExit("module classifications disagree with the Lean model")
            report["modules"] = modules
        print(json.dumps(report, ensure_ascii=False, sort_keys=True))


if __name__ == "__main__":
    main()
