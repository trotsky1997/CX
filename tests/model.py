#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exercise the stand-alone cx-model API, indexed modules and their wire contracts."""
import argparse
from hashlib import sha256
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

repo = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument("--cx", type=Path, help="also compile two offline Strict projects")
parser.add_argument("--compiler", type=Path, help="C++23 or CXC driver for the header API")
parser.add_argument("--include", type=Path, help="stand-alone include root containing cx/model.hpp")
parser.add_argument("--runtime-include", type=Path, help="external include root for cx/json.hpp")
parser.add_argument("--reflect", action="store_true", help="C++29 reflection in the header suite")
parser.add_argument("--schema", action="store_true", help="validate examples with jsonschema")
parser.add_argument("--index", type=Path, help="test a specific source index in place of the packaged one")
parser.add_argument("--tmp", type=Path, required=True)
parser.add_argument("--out", type=Path)
args = parser.parse_args()
if not args.cx and not args.compiler:
    parser.error("specify at least one of --cx and --compiler")
args.tmp.mkdir(parents=True, exist_ok=True)
report = {"format": "cx.model-tests/1", "system": os.name, "schema": args.schema, "checks": []}
env = {k: v for k, v in os.environ.items() if k not in {"CX_INDEX", "CX_SOURCE_ROOT"}}
if args.schema:
    from jsonschema import Draft202012Validator as Validator
    contract = json.loads((repo / "schema/model-errors.schema.json").read_bytes())
    Validator.check_schema(contract)


def inspect_errors(data, expected):
    assert data["format"] == "cx.model.errors/1" and not data["truncated"]
    assert [(item["type"], item["loc"]) for item in data["errors"]] == expected, data
    assert not any("input" in item for item in data["errors"])
    if args.schema:
        Validator(contract).validate(data)


def inspect_schema(schema, good, bad):
    assert schema["$schema"] == "https://json-schema.org/draft/2020-12/schema"
    if args.schema:
        Validator.check_schema(schema)
        validator = Validator(schema)
        validator.validate(good)
        assert not validator.is_valid(bad), bad


def check_output(data):
    row, errors, team, node, escaped = map(json.loads, data.splitlines())
    inspect_errors(errors, [
        ("greater_than_equal", ["seats"]), ("string_too_short", ["members", 0, "displayName"]),
        ("int_type", ["members", 0, "age"]), ("missing", ["members", 1, "displayName"]),
        ("less_than_equal", ["members", 1, "age"]), ("array_size", ["window"]),
        ("extra_forbidden", ["extra"]),
    ])
    member = row["members"][0]
    assert member == {"displayName": "小满", "age": 29, "comment": None, "groups": 1}
    assert team["x-cx-validator"] is True
    assert team["properties"]["backup"]["anyOf"][0] == {"$ref": "#/properties/members/items"}
    assert node["properties"]["children"]["items"] == {"$ref": "#"}
    assert escaped["properties"]["second"] == {"$ref": "#/properties/a~1~0%20b"}
    inspect_schema(team, row, dict(row, backup=dict(member, age=160)))
    inspect_schema(node, {"id": 1, "children": [{"id": 2}]}, {"id": 1, "children": [{}]})
    inspect_schema(escaped, {"a/~ b": member, "second": member},
                   {"a/~ b": member, "second": dict(member, age="23")})
    assert b"DO_NOT_DISCLOSE" not in data


def headers():
    compiler = args.compiler.absolute()
    profile = ["-std=c++29", "-freflection", "-DTEST_REFLECTION"] if args.reflect else ["-std=c++23"]
    include = args.include or repo / "cx-index/sources/cx-model/src"
    flags = [*profile, "-O0", "-g0", "-Wall", "-Wextra", "-Wpedantic", "-Werror",
             "-I", include.resolve(strict=True)]
    if args.runtime_include:
        flags.extend(["-I", args.runtime_include.resolve(strict=True)])
    exe = root / ("model.exe" if os.name == "nt" else "model")
    subprocess.run([compiler, *flags, repo / "tests/model.cpp", "-o", exe],
                   check=True, cwd=root, env=env)
    data = subprocess.check_output([exe], cwd=root, env=env).replace(b"\r\n", b"\n")
    check_output(data)
    report["checks"].append({"case": "reflection" if args.reflect else "explicit",
                             "compiler": compiler.name, "wireSha256": sha256(data).hexdigest()})
    errors = {
        "duplicate": ('m::field<&Bad::count>("x"), m::field<&Bad::name>("x")',
                      "invalid field constraint"),
        "twice": ('m::field<&Bad::count>("x"), m::field<&Bad::count>("y")',
                  "A member cannot be bound twice"),
        "type": ('m::field<&Bad::name>("x").range(0, 5)', "invalid field constraint"),
        "reversed": ('m::field<&Bad::count>("x").range(4, 3)', "invalid field constraint"),
    }
    for case, (rule, diagnostic) in errors.items():
        src = root / (case + ".cpp")
        src.write_text(
            '#include <cx/model.hpp>\nnamespace m = cx::model;\n'
            'struct Bad { int count; std::string name;\n'
            '  static constexpr auto cx_fields() { return m::fields(' + rule + '); }\n'
            '};\nint main() { return m::validate_json<Bad>("{}").has_value(); }\n', encoding="utf-8")
        p = subprocess.run([compiler, *flags, "-fsyntax-only", src], cwd=root,
                           capture_output=True, env=env)
        assert p.returncode and diagnostic.encode() in p.stderr, (case, p.stderr[-1400:])
        report["checks"].append({"case": case, "rejected": True})


def app(example, mode):
    cx = args.cx.resolve(strict=True)
    src = repo / "examples" / example
    project = root / example
    shutil.copytree(src / "src", project / "src")
    cfg = (src / "cx.toml").read_text(encoding="utf-8")
    (project / "cx.toml").write_text(cfg.split("[dependencies]")[0], encoding="utf-8")

    def run(*argv):
        p = subprocess.run([cx, *argv, "--offline", "--json"], cwd=project,
                           capture_output=True, env=env)
        data = json.loads(p.stdout)
        if p.returncode:
            issues = [(d.get("source"), d.get("line"), d.get("message"))
                      for d in data.get("diagnostics", [])[:10]]
            raise AssertionError((example, argv, issues or data.get("error"), p.stderr[-500:]))
        return data

    run("add", "cx-model", *(("--index-dir", args.index.resolve()) if args.index else ()))
    original = (project / "cx.lock").read_bytes()
    pinned, = json.loads(original)["requests"].values()
    dep = pinned["packages"]["cx-index:cx-model"]["config"]
    assert dep["cpp"] == mode and dep["requires"]["reflection"] == (mode == 29), dep
    assert dep["safety"]["mode"] == "strict"
    data = run("run", "--locked")
    assert data["exitCode"] == 0 and (project / "cx.lock").read_bytes() == original
    lines = data["stdout"].splitlines()
    if mode == 23:
        assert len(lines) == 2 and lines[0] == "Ada 4"
        inspect_errors(json.loads(lines[1]), [("missing", ["handle"]), ("less_than_equal", ["level"])])
    else:
        row, errors, schema = map(json.loads, lines)
        assert row == {"members": [{"displayName": "小满", "age": 23, "city": None}],
                       "active": True, "seats": 2}
        inspect_errors(errors, [("string_too_short", ["members", 0, "displayName"]),
                                ("greater_than_equal", ["members", 0, "age"]),
                                ("missing", ["members", 1, "displayName"]),
                                ("int_type", ["members", 1, "age"])])
        inspect_schema(schema, row, dict(row, members=[]))
    report["checks"].append({"case": example, "cpp": mode, "strict": True,
                             "wireSha256": sha256(("\n".join(lines)+"\n").encode()).hexdigest()})


with tempfile.TemporaryDirectory(dir=args.tmp.resolve(), prefix="cx models ") as tmp:
    root = Path(tmp)
    if args.compiler:
        headers()
    if args.cx:
        app("model-account", 23)
        app("model-team", 29)
if args.out:
    args.out.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
print(json.dumps(report))
