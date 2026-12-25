#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exercise real cppfront + CXC through CX. No network, global install or mocks."""
import argparse
import hashlib
import json
import os
import shutil
import subprocess
import tempfile
from pathlib import Path


def sha(file):
    return hashlib.sha256(file.read_bytes()).hexdigest()


def write(path, text):
    path.parent.mkdir(exist_ok=True, parents=True)
    path.write_bytes(text.encode("utf-8"))
    return path


def suite(cx, sdk, tmp):
    env = {key: value for key, value in os.environ.items()
           if not key.startswith("CX_CPPFRONT") and key != "CPPFRONT_INCLUDE"}
    env["CX_CXC"] = str(sdk / "bin" / ("cxc.exe" if os.name == "nt" else "cxc"))
    count = 0

    def run(cwd, *args, reject=None, variables=None):
        nonlocal count
        request = [str(cx), *map(str, args), "--json"]
        if args[0] in ("build", "check", "run", "test", "graph"):
            request += ["-j1"]
        result = subprocess.run(request, cwd=cwd, env={**env, **(variables or {})},
                                capture_output=True, timeout=300)
        try:
            payload = json.loads(result.stdout)
        except ValueError as error:
            raise AssertionError((request, result.stdout[:900], result.stderr[-1900:])) from error
        if reject:
            assert result.returncode != 0 and payload["ok"] is False, (request, payload)
            assert payload["error"]["code"] == reject, (request, payload)
        else:
            assert result.returncode == 0, (request, result.stderr[-2300:], payload)
        count += 1
        return payload

    def output(cwd, value, *args, **kwargs):
        response = run(cwd, "run", *args, **kwargs)
        assert response["stdout"].strip() == value, response
        return response

    tools = run(tmp, "tool", "cppfront", "info")
    assert tools["format"] == "cx-cppfront/1" and tools["executed"]
    assert tools["version"].startswith("cppfront compiler ")
    assert tools["language"] == "cx.cpp2/1" and tools["dialect"] == "cx"
    assert tools["minimumSafety"] == "strict"
    assert tools["executableSha256"] == sha(Path(tools["path"]))
    assert tools["builtin"] and tools["provider"] == "cxc"
    assert tools["headers"]["cpp2util.h"] == sha(sdk / "include/cxc/cpp2/cpp2util.h")
    pin = tools["sha256"]
    assert len(pin) == 64
    assert run(tmp, "tool", "cppfront", "info", variables={"CX_CPPFRONT_SHA256": "0" * 64})["sha256"] == pin
    assert run(tmp, "tool", "cppfront", "info", variables={"CX_CPPFRONT_ROOT": "./tools"})["sha256"] == pin
    explicit = {"CX_CPPFRONT_ROOT": "", "CX_CPPFRONT": tools["path"],
                "CX_CPPFRONT_INCLUDE": tools["include"]}
    assert run(tmp, "tool", "cppfront", "info", variables=explicit)["sha256"] == pin
    # Retired standalone frontend settings cannot redirect either language.
    plain = write(tmp / "plain.cpp", "int main() {}\n")
    ordinary = run(tmp, "check", plain, variables={"CX_CPPFRONT_ROOT": "invalid"})
    assert "frontend" not in ordinary["units"][0]

    single = tmp / "single 雪"
    entry = write(single / "hello world.cpp2",
                  '#include <iostream>\n#include "left/value.h2" // first\n'
                  '#include "right/value.h2"\n'
                  'main: () = { std::cout << left() + right() << "\\n"; }\n')
    write(single / "left/value.h2", '#include "detail.h2"\nleft: () -> int = detail();\n')
    detail = write(single / "left/detail.h2",
                   '#include "constants.hpp"\ndetail: () -> int = constant;\n')
    constant = write(single / "left/constants.hpp", "constexpr int constant = 19;\n")
    right = write(single / "right/value.h2", "right: () -> int = 23;\n")
    sentinels = [write(single / name, "unchanged\n") for name in
                 ("hello world.cpp", "left/value.h", "right/value.h", "cpp2_post_build.sh")]
    output(single, "42", entry)
    assert all(p.read_bytes() == b"unchanged\n" for p in sentinels)
    assert not (single / "cx.lock").exists()
    assert run(single, "check", right)["units"][0]["syntaxOnly"]
    write(constant, "constexpr int constant = 20;\n")
    output(single, "43", entry)
    write(detail, "detail: () -> int = 9;\n")
    output(single, "32", entry)
    detail.unlink()
    missing = run(single, "check", entry, reject="cppfront")
    assert "detail.h2" in missing["error"]["message"]
    write(tmp / "escaped.h2", "value: () -> int = 7;\n")
    write(detail, '#include "../../escaped.h2"\n')
    run(single, "check", entry, reject="path")
    write(detail, "detail: () -> int = {\n")
    failure = run(single, "check", entry, reject="cppfront")
    diagnostic = failure["diagnostics"][0]
    assert Path(diagnostic["source"]) == detail and diagnostic["line"] > 0, failure
    write(detail, "detail: () -> int = missing_cpp_name;\n")
    downstream = run(single, "check", entry, reject="compiler")
    origin = next(d for d in downstream["diagnostics"] if Path(d.get("source", "")) == detail)
    assert origin["line"] == 1 and origin["locationPrecision"] == "line"
    assert origin["generatedLocation"]["line"] > 1
    assert Path(origin["generatedLocation"]["file"]).suffix in (".h", ".hpp")
    run(single, "run", right, reject="source")

    project = tmp / "project"
    manifest = write(project / "cx.toml", '[package]\nname = "math"\ncpp = 23\n'
                     f'\n[cppfront]\nmode = "mixed"\nsha256 = "{pin}"\n')
    main = write(project / "src/main.cpp2",
                 '#include <iostream>\n#include "answer.h2"\nimport greetings;\n'
                 'main: () = { std::cout << answer() + hello() << "\\n"; }\n')
    header = write(project / "src/answer.h2", "answer: () -> int = 29;\n")
    write(project / "src/greetings.cpp2",
          "module;\nexport module greetings;\nexport auto hello() -> int;\n"
          "hello: () -> int = 13;\n")
    write(project / "tests/answer.cpp2", '#include "../src/answer.h2"\nimport greetings;\n'
                                        "main: () -> int = answer() + hello() - 42;\n")
    preview = run(project, "project", "plan")
    assert preview["tools"]["cppfront"]["executed"] is False
    assert next(x for x in preview["tasks"] if x["kind"] == "cppfront")["sources"] == [
        "src/greetings.cpp2", "src/main.cpp2"]
    assert not (project / ".cx").exists()
    check = run(project, "check")
    assert check["format"] == "cx-check/1" and check["ok"]
    first = run(project, "build", "--locked", "--offline")
    assert len(first["units"]) == 2
    units = {u["label"]: u for u in first["units"]}
    assert units["src/greetings.cpp2"]["module"] == "greetings"
    main_unit = units["src/main.cpp2"]
    assert main_unit["imports"] == ["greetings"] and main_unit["language"] == "cpp2"
    assert Path(main_unit["source"]) == main and main_unit["sourceSha256"] == sha(main)
    assert main_unit["frontend"]["sha256"] == pin
    assert main_unit["frontend"]["sourceMapFormat"] == "cx.cpp2.lines/1"
    assert "-cx-map" in main_unit["frontend"]["flags"]
    assert "-fcx-safety=strict" in main_unit["arguments"]
    generated = Path(main_unit["generatedSource"])
    assert generated.is_relative_to(project / ".cx") and sha(generated) == main_unit["generatedSha256"]
    assert len(main_unit["frontend"]["inputs"]) == 2
    db = json.loads((project / ".cx/compile_commands.json").read_bytes())
    assert any(Path(item["file"]) == generated for item in db)
    warm = run(project, "build")
    assert warm["compiled"] == 0 and warm["cached"] == 2
    assert all(item["frontend"]["cached"] and item["scanCached"] for item in warm["units"])
    output(project, "42")
    assert run(project, "test")["passed"] == 1
    mapping = next(e for e in main_unit["frontend"]["inputs"] if Path(e["source"]) == header)
    table = Path(mapping["sourceMap"])
    assert sha(table) == mapping["sourceMapSha256"]
    write(table, "7\t4000\n")
    repaired_map = run(project, "build")
    assert sha(table) == mapping["sourceMapSha256"] and repaired_map["compiled"] == 0
    write(header, "answer: () -> int = 30;\n")
    changed = run(project, "build")
    assert changed["compiled"] == changed["cached"] == 1
    assert next(u for u in changed["units"] if not u["cached"])["label"] == "src/main.cpp2"
    output(project, "43")
    write(generated, "#error wrong generated file\n")
    repaired = run(project, "build")
    assert not next(u for u in repaired["units"] if u["label"] == "src/main.cpp2")["frontend"]["cached"]
    assert sha(generated) == main_unit["generatedSha256"]
    if os.name != "nt":
        generated.unlink()
        generated.symlink_to(header)
        run(project, "build", reject="path")
        assert header.read_text().strip() == "answer: () -> int = 30;"
        generated.unlink()
    rebuilt = run(project, "build", "--rebuild")
    assert all(not u["frontend"]["cached"] for u in rebuilt["units"])
    clash = write(project / "src/main.cpp", "int main() {}\n")
    run(project, "check", reject="entry")
    clash.unlink()
    write(manifest, manifest.read_text().replace(pin, "0" * 64))
    run(project, "build", reject="pin")
    write(manifest, '[package]\nname="math"\n[cppfront]\ncommand="arbitrary-tool"\n')
    run(project, "check", reject="toml")

    pure = tmp / "pure"
    write(pure / "cx.toml", '[package]\nname="pure"\ncpp=29\n[cppfront]\nmode="pure"\n')
    write(pure / "src/main.cpp2", '#include "thing.h2"\n'
                                    'main: () = { std::cout << thing() << "\\n"; }\n')
    write(pure / "src/thing.h2", "thing: () -> int = 42;\n")
    pure_build = run(pure, "build")
    front = pure_build["units"][0]["frontend"]
    assert front["mode"] == "pure" and "-include-std" in front["flags"]
    pair = next(f for f in front["inputs"] if f["source"].endswith(".h2"))
    assert sha(Path(pair["definitions"])) == pair["definitionsSha256"]
    output(pure, "42")
    write(pure / "src/thing.h2", "int thing(){return 42;}\n")
    run(pure, "check", reject="cppfront")

    native = tmp / "native"
    write(native / "cx.toml", '[package]\nname="native"\ncpp=23\n[native]\nkind="app"\n'
          'output="native"\nsources=["program/main.cpp2","program/plus.cpp"]\n'
          '[native.common]\nincludes=["helpers"]\n')
    write(native / "program/plus.cpp", "int plus(int a, int b){return a+b;}\n")
    write(native / "program/main.cpp2", '#include <iostream>\n#include "value.h2"\n'
          'int plus(int, int);\nmain: () = { std::cout << plus(value(), 2) << "\\n"; }\n')
    helper = write(native / "helpers/value.h2", "value: () -> int = 40;\n")
    assert run(native, "check")["ok"]
    output(native, "42")
    assert run(native, "build")["cached"] == 2
    write(helper, "value: () -> int = 41;\n")
    output(native, "43")
    changed = run(native, "build")
    assert changed["cached"] == 2 and len([u for u in changed["units"] if "frontend" in u]) == 1

    # The Cpp2 template inherits CX's strict-by-default policy. Application
    # code must not acquire a way to inject a trusted source location.
    run(tmp, "new", "modern", "--cpp2")
    scaffold = tmp / "modern"
    config = (scaffold / "cx.toml").read_text()
    assert 'mode = "strict"' in config
    assert 'dialect = "cx"' in config and 'language = "cx.cpp2/1"' in config
    output(scaffold, "Hello, modern!")
    strict = run(scaffold, "check")["units"][0]
    assert not strict["frontend"]["lineDirectives"]
    assert "-fcx-safety=strict" in strict["arguments"]
    write(scaffold / "src/main.cpp2", '#line 5 "forged.cpp"\nint main(){}\n')
    assert "CX1110" in run(scaffold, "check", reject="compiler")["error"]["message"]
    run(tmp, "new", "legacy", "--cpp2", "--safety", "legacy", reject="safety")
    assert not (tmp / "legacy").exists()
    policy = tmp / "align"
    project_file = write(policy / "cx.toml", '[package]\nname="align"\n')
    source = write(policy / "src/main.cpp2",
                   'main: () -> int = {\n    local: int;\n    local = local + 1;\n    return local;\n}\n')
    problem = run(policy, "check", reject="cppfront")["diagnostics"][0]
    assert problem["code"] == "CX2007" and problem["category"] == "initialization"
    assert Path(problem["source"]) == source and problem["line"] == 3
    assert problem["use"]["line"] == 3 and problem["suggestions"]
    write(source, 'init: (out a: int, out b: int) = { a = 1; b = 2; }\n'
                  'main: () -> int = { v: int; init(out v, out v); return 0; }\n')
    conflict = run(policy, "build", reject="cppfront")["diagnostics"][0]
    assert conflict["code"] == "CX2001" and conflict["line"] == 2
    write(source, 'int read_raw(int* p) { return *p; }\nmain: () -> int = 1;\n')
    rejected = run(policy, "check", reject="compiler")["diagnostics"][0]
    assert rejected["code"] == "CX1003" and Path(rejected["source"]) == source
    assert rejected["line"] == 1 and rejected["generatedLocation"]["line"] > 1
    write(project_file, '[package]\nname="align"\n[safety]\nmode="legacy"\n')
    run(policy, "check", reject="safety")
    write(project_file, '[package]\nname="align"\n[cppfront]\ndialect="upstream"\n')
    run(policy, "check", reject="toml")
    write(project_file, '[package]\nname="align"\n[safety]\nmode="verified"\n')
    write(source, 'main: () -> int = 0;\n')
    verified = run(policy, "check")
    assert "-fcx-safety=verified" in verified["units"][0]["arguments"]
    run(tmp, "new", "values", "--lib", "--cpp2")
    assert run(tmp / "values", "test")["passed"] == 1
    run(tmp, "new", "multiple", "--workspace", "--cpp2")
    output(tmp / "multiple", "Hello, multiple!\n42" if os.name != "nt" else "Hello, multiple!\r\n42")

    # Copy only the files used by frontend inspection, without changing an
    # installed SDK or claiming this inspection fixture is a full compiler.
    copy = tmp / "damaged-cxc"
    driver = "bin/" + ("cxc.exe" if os.name == "nt" else "cxc")
    for relative in {driver, "share/cxc/sdk.json", "share/cxc/cpp2.json", *tools["componentFiles"]}:
        dest = copy / relative
        dest.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(sdk / relative, dest)
    selected = {"CX_CXC": str(copy / driver)}
    assert run(tmp, "tool", "cppfront", "info", variables=selected)["sha256"] == pin
    with (copy / "include/cxc/cpp2/cpp2util.h").open("ab") as stream:
        stream.write(b"// damaged\n")
    run(tmp, "tool", "cppfront", "info", reject="integrity", variables=selected)
    print(json.dumps({"format": "cx-cppfront-tests/1", "commands": count, "host": tools["host"],
                      "version": tools["version"], "sha256": pin, "status": "passed"}))


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--cx", type=Path, required=True)
    ap.add_argument("--root", type=Path, required=True, help="CXC SDK with the builtin Cpp2 frontend")
    ap.add_argument("--work", type=Path, help="parent of the private temporary workspace")
    args = ap.parse_args()
    if args.work:
        args.work.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="cx cpp2 ", dir=args.work) as tmp:
        suite(args.cx.resolve(strict=True), args.root.resolve(strict=True), Path(tmp).resolve())


if __name__ == "__main__":
    main()
