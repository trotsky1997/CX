#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Build a Cpp2 header-only module interface over a native C++ template provider."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

FIXTURES = Path(__file__).resolve().parent / "cppfront_fixtures"
DIAGNOSTICS = {"after_call": "CX2002", "after_catch": "CX2002",
               "escape_local": "CX2004", "escape_temporary": "CX2004"}


def require(condition, *detail):
    if not condition:
        raise AssertionError(detail)


def module_graph(build):
    units = {Path(unit["source"]).name: unit for unit in build["units"]}
    require(set(units) == {"main.cpp", "relay.cpp2", "native.cppm"}, units.keys())
    for unit in units.values():
        require("-fcx-safety=strict" in unit["arguments"], unit["arguments"])
    graph = {name: (u["module"], u["imports"]) for name, u in units.items()}
    require(graph == {"main.cpp": ("", ["relay.api"]),
                      "relay.cpp2": ("relay.api", ["relay.native"]),
                      "native.cppm": ("relay.native", [])}, graph)
    return units


def read_map(unit):
    frontend = unit["frontend"]
    require(frontend["language"] == "cx.cpp2/1" and frontend["dialect"] == "cx", frontend)
    require(frontend["lineDirectives"] is False, frontend)
    entries = {Path(record["source"]).name: record for record in frontend["inputs"]}
    require(set(entries) == {"relay.cpp2", "templates.h2"}, entries.keys())
    for row in entries.values():
        for key in ("source", "generated", "sourceMap"):
            digest = hashlib.sha256(Path(row[key]).read_bytes()).hexdigest()
            require(digest == row[key + "Sha256"], key, row)
    entry = entries["relay.cpp2"]
    offset = entry["generatedLineOffset"]
    source = Path(entry["source"]).read_text(encoding="utf-8").splitlines()
    code = Path(entry["generated"]).read_text(encoding="utf-8").splitlines()
    table = Path(entry["sourceMap"]).read_text(encoding="ascii").splitlines()
    rows = [(int(a) + offset, int(b)) for a, b in (row.split()[:2] for row in table)]
    include = code.index("#include <cpp2util.h>") + 1
    declaration = code.index("export module relay.api;") + 1
    require(offset == 1 and code[0] == "module;", code)
    require(code.index("#include <utility>") + 1 < include < declaration, code)
    require(all(a < b for (a, _), (b, _) in zip(rows, rows[1:])), rows)
    require(not any(line in {1, include} for line, _ in rows), rows)
    for text in ("#include <utility>", "export module relay.api;", "import relay.native;", "export {"):
        require((code.index(text) + 1, source.index(text) + 1) in rows, text, rows)
    return {"global": 1, "support": include, "declaration": declaration, "sourceRows": len(rows)}


def check_diagnostic(result, file, code, line):
    errors = [d for d in result["diagnostics"] if d["severity"] == "error"]
    require(errors, file, result["error"])
    issue = errors[0]
    require(issue["code"] == code and Path(issue["source"]) == file and issue["line"] == line,
            file, line, code, issue)
    if file.suffix in {".cpp2", ".h2"}:
        require(issue["generatedLocation"]["line"] > line, issue)
    return issue


def run(args, work):
    env = {k: v for k, v in os.environ.items()
           if not k.startswith("CX_CPPFRONT") and k != "CPPFRONT_INCLUDE"}
    compiler = (args.root / "bin" / ("cxc.exe" if os.name == "nt" else "cxc")).resolve(strict=True)
    require(not args.cxc or args.cxc.samefile(compiler), "--cxc must belong to --root")
    env["CX_CXC"] = str(compiler)
    project = work / "relay"
    shutil.copytree(FIXTURES / "modules", project)
    directory = project / "src"
    provider = directory / "relay.cpp2"
    header = directory / "templates.h2"
    original = provider.read_text(encoding="utf-8")
    templates = header.read_text(encoding="utf-8")
    report = {"commands": 0, "cases": {}, "locations": {}}

    def cx(*options, reject=False, tool=args.cx):
        command = [str(tool), *options, "--offline", "--json", "-j1"]
        proc = subprocess.run(command, cwd=project, env=env, capture_output=True, timeout=420)
        report["commands"] += 1
        try:
            data = json.loads(proc.stdout)
        except ValueError as exc:
            raise AssertionError((options, proc.stdout[:500], proc.stderr[-1000:])) from exc
        if reject:
            require(proc.returncode > 0 and data["error"]["code"] == "compiler", options,
                    data.get("error"), data.get("diagnostics", [])[:1])
        else:
            require(proc.returncode == 0, options, data.get("error"), data.get("diagnostics", [])[:1])
        return data

    def expect_output(value):
        execution = cx("run", "--locked")
        require(execution["exitCode"] == 0 and execution["stdout"].strip() == f"template relay {value}",
                value, execution["exitCode"], execution.get("stdout"), execution.get("stderr"))

    if args.baseline_cx:
        # Use canonical spelling so the old whitespace bug cannot explain this failure.
        provider.write_text(original.replace("module /* global */ ;", "module;"), encoding="utf-8")
        failure = cx("check", reject=True, tool=args.baseline_cx)
        errors = [d for d in failure["diagnostics"] if d["severity"] == "error"]
        require(any("conflicting declaration" in d["message"] and "relay.api" in d["message"]
                    for d in errors), errors[:1])
        report["baseline"] = {"conflictingDeclaration": True, "errors": len(errors)}
        provider.write_text(original, encoding="utf-8")

    cx("check")
    build = cx("build", "--locked")
    units = module_graph(build)
    frontend = units["relay.cpp2"]["frontend"]
    report.update(host=build["host"], language=frontend["language"], revision=frontend.get("revision"),
                  modules=["relay.native", "relay.api"], sourceMap=read_map(units["relay.cpp2"]))
    warm = module_graph(cx("build", "--locked"))
    require(all(unit["cached"] for unit in warm.values()), "uncached objects in repeated build")
    require(warm["relay.cpp2"]["frontend"]["cached"], "unexpected retranslation")
    expect_output(42)
    tests = cx("test", "--locked")
    require(tests["passed"] == 1, tests.get("passed"))
    report.update(cached=len(warm), tests=tests["passed"])

    # A changed Cpp2 definition must propagate via the BMI to the C++ instantiation.
    header.write_text(templates.replace("value + 1;", "value + 2;"), encoding="utf-8")
    changed = module_graph(cx("build", "--locked"))
    rebuilt = sorted(k for k, unit in changed.items() if not unit["cached"])
    require(rebuilt == ["main.cpp", "relay.cpp2"], rebuilt)
    expect_output(43)
    report.update(rebuilt=rebuilt, outputs=[42, 43])
    header.write_text(templates, encoding="utf-8")

    files = sorted((FIXTURES / "module_calls").glob("*.cpp*"))
    require({p.name for p in files} == {k + suffix for k in DIAGNOSTICS for suffix in (".cpp", ".cpp2")},
            "unexpected module call corpus")
    for file in files:
        code = DIAGNOSTICS[file.stem]
        probe = directory / ("probe" + file.suffix)
        shutil.copyfile(file, probe)
        lines = probe.read_text(encoding="utf-8").splitlines()
        line = next(i for i, text in enumerate(lines, 1)
                    if "return observe(" in text or "identity(" in text)
        issue = check_diagnostic(cx("check", "--locked", reject=True), probe, code, line)
        report["cases"][file.name] = issue["code"]
        report["locations"][file.name] = issue["line"]
        probe.unlink()

    # An instantiation error has a caller in plain C++ and a definition in Cpp2.
    header.write_text(templates.replace("value + 1;", "missing_impl(value);"), encoding="utf-8")
    main = directory / "main.cpp"
    caller = next(i for i, text in enumerate(main.read_text(encoding="utf-8").splitlines(), 1)
                  if "stamp(41)" in text)
    issue = check_diagnostic(cx("build", "--locked", reject=True), main, "CX4002", caller)
    definitions = [d for d in issue["related"] if Path(d["source"]) == header]
    require(issue["primaryRole"] == "instantiation" and len(definitions) == 1, issue)
    definition = definitions[0]
    require(definition["line"] == 1 and definition["generatedLocation"]["line"] > 1, definition)
    report["templateError"] = {"code": issue["code"], "caller": caller, "definition": definition["line"]}
    header.write_text(templates, encoding="utf-8")

    # Force an ordinary backend error after both synthetic insertions.
    provider.write_text(original + 'static_assert(false, "relay source row");\n', encoding="utf-8")
    line = len(original.splitlines()) + 1
    issue = check_diagnostic(cx("check", "--locked", reject=True), provider, "CX4009", line)
    require(issue["generatedLocation"]["line"] == line + 2, issue)
    report["providerError"] = {"code": issue["code"], "line": line,
                               "generated": issue["generatedLocation"]["line"]}
    # Without a user preamble the first declaration needs an implicit global fragment.
    implicit = "export\tmodule " + original.split("export module ", 1)[1]
    provider.write_text(implicit, encoding="utf-8")
    expect_output(42)
    report["implicitFragment"] = 42
    report["status"] = "passed"
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", required=True, type=Path)
    parser.add_argument("--root", required=True, type=Path, help="host CXC SDK containing its built-in Cpp2 frontend")
    parser.add_argument("--cxc", type=Path, help="compatibility spelling; must be the driver under --root")
    parser.add_argument("--baseline-cx", type=Path, help="reproduce header attachment failure with old CX")
    parser.add_argument("--work", type=Path, help="parent of temporary project")
    args = parser.parse_args()
    for key in ("cx", "root", "cxc", "baseline_cx"):
        value = getattr(args, key)
        if value:
            setattr(args, key, value.resolve(strict=True))
    if args.work:
        args.work.mkdir(exist_ok=True, parents=True)
    with tempfile.TemporaryDirectory(dir=args.work, prefix="module test ") as folder:
        print(json.dumps(run(args, Path(folder).resolve()), sort_keys=True))


if __name__ == "__main__":
    main()
