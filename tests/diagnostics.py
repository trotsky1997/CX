#!/usr/bin/env python3
"""Black-box diagnostics and privacy tests. Requires a real C++ toolchain."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import tempfile

JOBS = """#include <vector>
#include <memory>
struct Job { int priority; };
int main() {
    std::vector<std::unique_ptr<Job>> jobs;
    auto job = std::make_unique<Job>(4);
    jobs.push_back(job);
    return job->priority;
}
"""
CASES = {
    "syntax": "int main() {\n    auto count = 42\n    return count;\n}\n",
    "typo": "int main() {\n    int count = 42;\n    return cont;\n}\n",
    "args": 'void publish(int count) {}\nint main(){\n    publish("hello");\n}\n',
    "concept": "#include <concepts>\ntemplate<std::integral T> int steps(T n){return n;}\n"
               "int main(){return steps(2.5);}\n",
    "header": '#include "cx_definitely_missing/test.h"\nint main() {}\n',
    "jobs": JOBS,
    "undefined": "int answer();\nint main() {return answer();}\n",
    "typo_utf": 'int main(){\n  char text[] = "汉字";\n\tint 条数 = 5; return 条輸;\n}\n',
    "move": '#include <string>\nint main() {\n    std::string job("warm");\n'
            "    auto copy = std::move(job);\n    return job.empty() ? 1 : 0;\n}\n",
    "other": "struct Job {};\nvoid push_back(int);\nint main(){Job job;push_back(job);}\n",
    "many": "int a = missing_a;\nint b = missing_b;\nint main(){}\n",
    "overloads": "struct X{};void g(int);void g(double);int main(){g(X{});}\n",
    "assertion": 'static_assert(false, "forgot passphrase: use of deleted function");\n',
    "directive": '#error no matching function for call to foo\n',
    "guard": "int main(){return 0;}\n",
    "unused": "int main(){int unused=1;return 0;}\n",
    "bad_semantic": "main: () -> int = {\n    local: int;\n    local = local + 1;\n    return local;\n}\n",
    "bad_nested": "int value(int* p) { return *p; }\nmain: () -> int = 0;\n",
}


def run(args, root):
    env = {k: v for k, v in os.environ.items() if not k.startswith("CX_CPPFRONT")}
    env.update(NO_COLOR="1", TERM="dumb", LC_ALL="C.UTF-8",
               CX_DIAGNOSTIC_PRIVATE="never-emit-env-04c7")
    if args.cxc:
        env["CX_CXC"] = str(args.cxc.resolve())
    compiler = ("--compiler", args.compiler) if args.compiler else ()
    inputs = {}
    for key, body in CASES.items():
        path = root / ("名字 π.cpp" if key == "typo_utf" else key +
                       (".cpp2" if key.startswith("bad_") else ".cpp"))
        path.write_bytes(body.encode())
        inputs[key] = path
    results = []
    evidence = {}

    def command(key, argv, *, reject=True, machine=True):
        cmd = [str(args.cx), *map(str, argv)]
        if machine:
            cmd.append("--json")
        p = subprocess.run(cmd, cwd=root, env=env, capture_output=True, timeout=360)
        out = p.stdout.decode("utf-8", "strict")
        err = p.stderr.decode("utf-8", "replace")
        assert p.returncode == int(reject), (cmd, p.returncode, out[:1000], err[-1800:])
        assert "never-emit-env-04c7" not in out + err and "\x1b" not in out + err
        results.append({"id": key, "exit": p.returncode, "json": machine})
        if not machine:
            assert not out, (cmd, out[:400])
            evidence.setdefault(key, {})["terminal"] = err
            return err
        data = json.loads(out)
        if args.schema and data.get("diagnosticSchema"):
            validator.validate(data)
        evidence.setdefault(key, {})["machine"] = data
        return data

    if args.schema:
        import jsonschema
        schema_path = Path(__file__).resolve().parents[1] / "schema/diagnostics.schema.json"
        schema = json.loads(schema_path.read_bytes())
        jsonschema.Draft202012Validator.check_schema(schema)
        validator = jsonschema.Draft202012Validator(schema)

    def problem(key, want=None, *, human=False, more=(), link=False):
        path = inputs[key]
        cmd = ["run" if link else "check", path.name, *compiler, *more]
        data = command(key, cmd)
        assert data["format"] == "cx-error/1" and not data["ok"]
        assert data["diagnosticSchema"] == "cx.diagnostics.v1", (key, data)
        diagnostics = data["diagnostics"]
        errors = [r for r in diagnostics if r["severity"] == "error"]
        assert errors, (key, data)
        row = errors[0]
        if want:
            assert row["code"] == want, (key, row)
        results[-1]["code"] = row["code"]
        if human:
            raw = command(key, cmd, machine=False)
            assert "cx[compiler]" not in raw and "cx[cppfront]" not in raw, (key, raw[:500])
            if want:
                assert "error[" + want + "]" in raw
            assert len(raw.splitlines()) < 24, raw
        assert not any("\x1b" in json.dumps(item, ensure_ascii=False) for item in errors)
        assert inputs[key].read_bytes() == CASES[key].encode()
        return row

    primary = not args.compiler or args.compiler == "cxc"
    row = problem("jobs", "CX4007", human=True)
    assert Path(row["source"]) == inputs["jobs"] and row["line"] == 7, row
    assert row["byteColumn"] == 20 and row["endByteColumn"] == 23 and row["argument"] == "job"
    later = next(n for n in row["related"] if n["role"] == "possibleLaterUse")
    assert later["line"] == 8 and later["provenance"] == "spelling"
    assert any(n["role"] == "backend" for n in row["related"])
    assert all(a["applicability"] == "review" and "edits" not in a for a in row["actions"])
    assert "alloc_traits.h" not in evidence["jobs"]["terminal"]
    if args.typed:
        assert row["classification"] == "frontend" and row["primaryRole"] == "argument"
        op = row["operation"]
        assert op["binding"] == "const&" and op["deletedCopy"]["owner"].startswith("std::unique_ptr")
        assert op["argument"]["declaration"]["line"] == 6
    raw = command("verbose", ["check", "jobs.cpp", *compiler, "-v"], machine=False)
    assert "construct_at" in raw and "alloc_traits.h" in raw
    row = problem("typo", "CX4002", human=True)
    assert row["name"] == "cont" and row["byteColumn"] == 12
    if primary:
        for action in row.get("actions", []):
            assert action["applicability"] == "review"
            assert all(Path(x["file"]) == inputs["typo"] for x in action["edits"])
    row = problem("syntax", "CX4013", human=True)
    assert row["primaryRole"] in {"detectedAt", "insertion"}
    if row["line"] == 3:
        assert any(n["role"] == "context" and n["line"] == 2 for n in row["related"])
    row = problem("args", "CX4004", human=True)
    assert row["expected"] == "int" and "char" in row["actual"]
    if args.typed:
        assert row["classification"] == "frontend" and row["fact"]["kind"] == "conversion"
    row = problem("concept", "CX4006", human=True)
    assert "double" in row["title"] or "double" in row["failedRequirement"]
    if args.typed:
        assert row["classification"] == "frontend" and row["requirement"]["evaluatedTo"] is False
        assert row["expected"] == "std::integral" and row["actual"] == "double"
    row = problem("header", "CX4003", human=True)
    assert row["stage"] == "preprocess" and row["header"] == "cx_definitely_missing/test.h"
    row = problem("undefined", "CX4010", link=True, human=True)
    assert row["stage"] == "link" and "answer" in row["symbol"]
    if primary:
        row = problem("typo_utf", "CX4002", human=True)
        assert row["columnUnit"] == "display" and row["name"] == "条輸", row
        line = row["excerpt"].encode("utf-8")
        assert line[row["byteColumn"] - 1:row["endByteColumn"] - 1].decode() == "条輸"
        row = problem("move", "CX2002", human=True, more=("--strict",))
        assert row["line"] == 5
        assert {"origin", "stateChange"} <= {n["role"] for n in row["related"]}
        assert [(n["role"], n["line"]) for n in row["related"] if n["role"] in ("origin","stateChange")] == [
            ("origin", 3), ("stateChange", 4)]
    if args.cxc_root:
        row = problem("bad_semantic", "CX2007", human=True)
        assert row["stage"] == "cpp2" and row["line"] == 3 and "local" in row["excerpt"]
        row = problem("bad_nested", "CX1003", human=True)
        assert Path(row["source"]) == inputs["bad_nested"]
        assert row["locationPrecision"] == "line" and "generatedLocation" in row
        assert not any(k in row for k in ("byteColumn", "actions", "endColumn", "fixits"))
    row = problem("other")
    assert row["code"] not in {"CX4007", "CX4015"}
    row = problem("overloads", "CX4005")
    assert not ({"actual", "expected"} & set(row))
    problem("assertion", "CX4009")
    if primary:
        row = problem("directive")
        assert row["code"] not in {"CX4005", "CX4007"}, row
    problem("many")
    errors = evidence["many"]["machine"]["diagnostics"]
    assert {d.get("line") for d in errors if d["severity"] == "error"} >= {1, 2}
    good = command("success", ["check", inputs["guard"].name, *compiler], reject=False)
    assert good["diagnostics"] == []
    for code in ["CX4002", "CX4007", "CX4010", "CX4015", "CX2003"]:
        explained = command("explain_" + code, ["explain", code], reject=False)
        assert explained["code"] == code and explained.get("suggestions")
    if args.samples:
        args.samples.mkdir(parents=True, exist_ok=True)
        for k, val in evidence.items():
            if k not in inputs:
                continue
            body = {"sourceText": CASES[k], **val}
            (args.samples / (k + ".json")).write_text(
                json.dumps(body, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    return results


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    parser.add_argument("--tmp", required=True, type=Path)
    parser.add_argument("--cxc", type=Path)
    parser.add_argument("--compiler", choices=("gcc", "clang", "cxc"))
    parser.add_argument("--cxc-root", type=Path, help="complete host CXC SDK; also exercise built-in Cpp2 diagnostics")
    parser.add_argument("--typed", action="store_true")
    parser.add_argument("--schema", action="store_true")
    parser.add_argument("--out", type=Path)
    parser.add_argument("--samples", type=Path, help="local raw fixtures for review only")
    args = parser.parse_args()
    args.cx = args.cx.resolve(strict=True)
    if args.cxc_root:
        args.cxc_root = args.cxc_root.resolve(strict=True)
        driver = args.cxc_root / "bin" / ("cxc.exe" if os.name == "nt" else "cxc")
        if args.cxc and not args.cxc.resolve(strict=True).samefile(driver):
            parser.error("--cxc must be the driver under --cxc-root")
        args.cxc = driver.resolve(strict=True)
    args.tmp.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=args.tmp, prefix="cx diagnostic ") as d:
        cases = run(args, Path(d).resolve())
    report = {"schema": "cx.diagnostic-tests.v1", "host": os.name,
              "compiler": args.compiler or "cxc", "typed": args.typed,
              "cpp2": bool(args.cxc_root), "cxcRoot": str(args.cxc_root) if args.cxc_root else None, "passed": len(cases), "cases": cases,
              "driverSha256": hashlib.sha256(args.cx.read_bytes()).hexdigest()}
    if args.out:
        args.out.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print("Diagnostics", report["compiler"], report["host"], report["passed"], "checks passed")
