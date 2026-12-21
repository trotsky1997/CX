#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exercise bidirectional owner/view calls and Cpp2 exceptional control flow."""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

BASE = Path(__file__).resolve().parent / "cppfront_fixtures"
BORROWS = {
    "view_owned": ("CX2004", 5),
    "view_temporary": ("CX2004", 3),
    "span_owned": ("CX2004", 5),
    "view_mutation": ("CX2008", 6),
    "span_mutation": ("CX2003", 7),
    "token_consumed": ("CX2002", 6),
    "token_caught": ("CX2002", 12),
    "cpp_caller": ("CX2004", 5),
}
CONTINUE = {"throw_true", "throw_false", "throw_nested", "catch_exit", "reset_after_catch"}
REJECT = {"call_before_reset", "catch_resume", "catch_outer", "normal_transfer"}


def require(test, *detail):
    if not test:
        raise AssertionError(detail)


def run(args, work):
    env = {k: v for k, v in os.environ.items()
           if not k.startswith("CX_CPPFRONT") and k != "CPPFRONT_INCLUDE"}
    env["CX_CXC"] = str(args.root / "bin" / ("cxc.exe" if os.name == "nt" else "cxc"))
    report = {"commands": 0, "borrows": {}}

    def invoke(argv, cwd):
        result = subprocess.run(list(map(str, argv)), cwd=cwd, env=env, capture_output=True, timeout=300)
        report["commands"] += 1
        return result

    def cx(cwd, *options, reject=None):
        command = [args.cx, *options, "--offline", "--json", "-j1"]
        proc = invoke(command, cwd)
        try:
            result = json.loads(proc.stdout)
        except ValueError as exc:
            raise AssertionError((options, proc.stdout[:500], proc.stderr[-1100:])) from exc
        if reject:
            require(proc.returncode > 0 and result["error"]["code"] == reject, options, result)
        else:
            require(proc.returncode == 0, options, proc.stderr[-1800:], result)
        return result

    app = work / "common"
    shutil.copytree(BASE / "ownership", app)
    output = cx(app, "run")
    require(output["exitCode"] == 0 and output["stdout"].strip() == "ownership 42", output)
    checks = cx(app, "test", "--locked")
    require(checks["passed"] == 1, checks)
    report.update(host=output["host"], common="ran", tests=checks["passed"])
    borrowed = work / "borrows"
    shutil.copytree(BASE / "borrow", borrowed)
    shutil.copyfile(app / "src/owner.hpp", borrowed / "owner.hpp")
    files = sorted(p for p in borrowed.iterdir() if p.suffix in (".cpp", ".cpp2"))
    require({p.stem for p in files} == set(BORROWS), "unexpected borrow corpus")
    for file in files:
        code, line = BORROWS[file.stem]
        result = cx(borrowed, "check", file, "--strict", reject="compiler")
        issue = result["diagnostics"][0]
        require(issue["code"] == code and Path(issue["source"]) == file and issue["line"] == line,
                file, issue)
        if file.suffix == ".cpp2":
            require(issue["generatedLocation"]["line"] > line, file, issue)
        report["borrows"][file.stem] = {"code": code, "line": line}

    folder = work / "flow"
    shutil.copytree(BASE / "exit", folder)
    shutil.copyfile(app / "src/owner.hpp", folder / "owner.hpp")
    cases = sorted(folder.glob("*.cpp2"))
    require({p.stem for p in cases} == CONTINUE | REJECT, "unexpected exit corpus")

    def classify(root):
        outcomes = {}
        exe = root / "libexec/cxc" / ("cppfront.exe" if os.name == "nt" else "cppfront")
        for file in cases:
            generated = file.with_suffix(".cpp")
            generated.unlink(missing_ok=True)
            proc = invoke([exe, "-quiet", "-cx-map", file.name], folder)
            if proc.returncode == 0:
                require(generated.is_file(), file, "missing generated C++")
                outcomes[file.stem] = "accept"
            else:
                require(proc.returncode == 1 and b"[CX2002]" in proc.stderr and not generated.exists(),
                        file, proc.stderr[:1000])
                outcomes[file.stem] = "CX2002"
        return outcomes

    if args.exit_root and args.exit_root != args.root:
        report["baseline"] = classify(args.root)
    current = args.exit_root or args.root
    candidate = report["exits"] = classify(current)
    for name, status in candidate.items():
        require(status == ("accept" if name in CONTINUE else "CX2002"), name, status)
    # Only accepted definitions are compiled or executed. Cross a real
    # C++ translation-unit boundary for all four input combinations.
    env["CX_CXC"] = str(current / "bin" / ("cxc.exe" if os.name == "nt" else "cxc"))
    for name in ("exits.hpp", "exits.cpp"):
        shutil.copyfile(folder / name, app / "src" / name)
    definitions = ['#include "exits.hpp"\n']
    definitions.extend(file.read_text(encoding="utf-8") for file in cases if file.stem in CONTINUE)
    (app / "src/flows.cpp2").write_text("\n".join(definitions), encoding="utf-8")
    (app / "tests/exceptions.cpp2").write_text(
        '#include "../src/exits.hpp"\nmain: () -> int = check_exits();\n', encoding="utf-8")
    check = cx(app, "test")
    require(check["passed"] == 2, check)
    report.update(exitTests=check["passed"], exitCalls=len(CONTINUE) * 4)
    report["status"] = "passed"
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", required=True, type=Path)
    parser.add_argument("--root", required=True, type=Path, help="host CXC SDK containing its built-in Cpp2 frontend")
    parser.add_argument("--exit-root", type=Path, help="maintainer comparison with an alternative complete CXC SDK")
    parser.add_argument("--work", type=Path, help="parent for the temporary test directory")
    args = parser.parse_args()
    for key in ("cx", "root", "exit_root"):
        if path := getattr(args, key):
            setattr(args, key, path.resolve(strict=True))
    if args.work:
        args.work.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="cppfront ownership ", dir=args.work) as tmp:
        print(json.dumps(run(args, Path(tmp).resolve()), sort_keys=True))


if __name__ == "__main__":
    main()
