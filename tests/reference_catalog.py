#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Test unsupported inputs, nested branches, and a real linked CX producer."""
import argparse
import importlib.util
import json
from pathlib import Path
import tempfile

spec = importlib.util.spec_from_file_location(
    "reference_catalog", Path(__file__).resolve().parents[1]/"tools"/"reference_catalog.py")
ref = importlib.util.module_from_spec(spec)
spec.loader.exec_module(ref)


def unit():
    cli = {"format":"cx-cli/2","schema":2,"version":"example",
           "commands":[{"path":["pkg","info"],
                        "options":[{"name":"--name","type":"TEXT","default":False,
                                    "validation":{"kind":"choices","choices":["a","b"]}}]}]}
    schema = {"$schema":"example","oneOf":[{"properties":{"a/b":{"const":"mode1","default":0}}},
                                         {"properties":{"a~b":{"$ref":"#/$defs/choice"}}}],
              "$defs":{"choice":{"type":"string"}}}
    ref.validate(cli,schema)
    md = ref.cli_markdown(cli)
    assert "cx pkg info" in md and "Legacy handler" not in md and "Default: ` false `" in md
    assert "Deprecation status: Not declared by producer" in md
    md = ref.schema_markdown(schema)
    assert "#/oneOf/0/properties/a~1b" in md and "#/oneOf/1/properties/a~0b" in md
    assert '"mode1"' in md and "#/$defs/choice" in md and "Default: ` 0 `" in md
    for a,b in [
        ({**cli,"format":"cx-cli/1"},schema),
        ({**cli,"commands":[{**cli["commands"][0],"aliases":[["show"]]}]},schema),
        ({**cli,"commands":cli["commands"]*2},schema),
        ({**cli,"commands":[{"path":[],"options":[]}]},schema),
        (cli,{}),
    ]:
        try:
            ref.validate(a,b)
        except ValueError:
            pass
        else:
            raise AssertionError("unsupported producer accepted")
    nested_schema = {
        "$schema": "example",
        "properties": {
            "a~/b": {"default": None, "prefixItems": [
                False, {"$ref": "#/$defs/recursive"}]},
            "enabled": {"default": False},
            "unknown": {"type": "string"},
        },
        "$defs": {"recursive": {"properties": {
            "next": {"$ref": "#/$defs/recursive"}}}},
        "dependentSchemas": {"enabled": True},
    }
    ref.validate(cli, nested_schema)
    entries = {pointer: node for pointer, _, node in ref.schema_nodes(nested_schema)}
    assert entries["#/properties/a~0~1b/prefixItems/0"] is False
    assert entries["#/dependentSchemas/enabled"] is True
    assert entries["#/$defs/recursive/properties/next"] == {"$ref": "#/$defs/recursive"}
    assert "#/$defs/recursive/properties/next/$ref" not in entries
    md = ref.schema_markdown(nested_schema)
    assert "#/properties/a~0~1b/prefixItems/0" in md
    assert "- Boolean schema: ` false `" in md
    assert "- Boolean schema: ` true `" in md
    assert "- Default: ` null `" in md
    assert "- Default: ` false `" in md
    assert "- Default: Not declared by producer" in md
    original = ref.load_command
    try:
        def invalid_producer(cx, *args):
            return {**cli, "format":"cx-cli/1"} if args[0]=="help" else schema
        ref.load_command = invalid_producer
        with tempfile.TemporaryDirectory() as parent:
            out = Path(parent)/"must-not-exist"
            try:
                ref.generate(Path("unused"),out)
            except ValueError:
                assert not out.exists()
            else:
                raise AssertionError("invalid producer wrote reference")
    finally:
        ref.load_command = original


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--cx",type=Path,required=True)
    args=p.parse_args()
    unit()
    cx=args.cx.resolve(strict=True)
    with tempfile.TemporaryDirectory() as path:
        out=Path(path)
        count,nodes=ref.generate(cx,out)
        cli=ref.load_command(cx,"help","--format=json-v2")
        schema=ref.load_command(cx,"project","schema","--json")
        assert json.loads((out/"cli.json").read_text())==cli
        assert json.loads((out/"manifest.json").read_text())==schema
        assert count==len(cli["commands"]) and nodes>len(schema.get("$defs",{}))
        md=(out/"cli.md").read_text()
        for command in cli["commands"]:
            assert "## cx "+" ".join(command["path"])+"\n" in md
        md=(out/"manifest.md").read_text()
        assert "#/oneOf/" in md and "#/$defs/" in md and "const:" in md
        assert not any(command["path"]==["sync"] for command in cli["commands"])
        print(f"Reference source and rendered coverage: {count} real commands, {nodes} schema nodes")

if __name__=="__main__":
    main()
