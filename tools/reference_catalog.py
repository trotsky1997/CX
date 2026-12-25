#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Generate reference data/pages from an actual CX executable, never from prose."""
import argparse
import json
import subprocess
from pathlib import Path


def load_command(cx, *args):
    output = subprocess.run([cx, *args], check=True, capture_output=True, text=True, timeout=60)
    return json.loads(output.stdout)


def validate(cli, schema):
    if not isinstance(cli, dict) or cli.get("format") != "cx-cli/2" or cli.get("schema") != 2:
        raise ValueError("unsupported CLI catalog (expected cx-cli/2)")
    if not isinstance(cli.get("commands"), list) or not cli["commands"]:
        raise ValueError("CLI catalog has no commands")
    seen = set()
    for row in cli["commands"]:
        path = row.get("path")
        if (not isinstance(path, list) or not path or
                any(not isinstance(x, str) or not x for x in path)):
            raise ValueError("invalid CLI command path")
        if tuple(path) in seen:
            raise ValueError(f"duplicate CLI path: {path}")
        seen.add(tuple(path))
        if not isinstance(row.get("options"), list):
            raise ValueError(f"invalid CLI options: {path}")
        for field in row["options"]:
            if not isinstance(field, dict) or not isinstance(field.get("name"), str):
                raise ValueError(f"invalid CLI option descriptor: {path}")
    if (not isinstance(schema, dict) or not isinstance(schema.get("$schema"), str)
            or not any(key in schema for key in ("properties", "oneOf", "allOf", "anyOf", "$ref"))):
        raise ValueError("unsupported manifest schema: expected a JSON schema object")


def scalar(value):
    return json.dumps(value, ensure_ascii=False, separators=(",", ":"))


def display(value):
    # Inline code with literal pipe/newline/angle characters safe for Markdown.
    word = scalar(value).replace("|", "&#124;").replace("<", "&lt;").replace(">", "&gt;")
    ticks = "`"
    while ticks in word:
        ticks += "`"
    return f"{ticks} {word} {ticks}"


def declared(row, field):
    return display(row[field]) if field in row else "Not declared by producer"


def cli_markdown(cli):
    lines = ["# CX CLI reference", "",
             "Generated from `cx help --format=json-v2`. Version: " + declared(cli, "version") + ".",
             "Fields not present in the producer are not inferred. JSON contains the original catalog.",
             ""]
    for command in sorted(cli["commands"], key=lambda row: tuple(row["path"])):
        lines += ["## cx " + " ".join(command["path"]), "",
                  "Description: " + str(command.get("description", "Not declared by producer")),
                  "", "Category: " + declared(command, "category"),
                  "", "Legacy handler: " + declared(command, "legacyHandler"),
                  "", "Compatibility aliases: " + declared(command, "aliases"),
                  "", "Deprecation status: " + declared(command, "deprecated"),
                  "", "Output: " + declared(command, "output"), ""]
        for opt in command["options"]:
            lines += ["### " + str(opt["name"]), "",
                      str(opt.get("description", "Not declared by producer")), "",
                      "- Names: " + declared(opt, "names"),
                      "- Type: " + declared(opt, "type"),
                      "- Scope: " + declared(opt, "scope"),
                      "- Positional: " + declared(opt, "positional"),
                      "- Required: " + declared(opt, "required"),
                      "- Arity: " + declared(opt, "arity"),
                      "- Repeated / variadic: " + declared(opt, "repeated") + " / " + declared(opt, "variadic"),
                      "- Separator: " + declared(opt, "separator"),
                      "- Validation: " + declared(opt, "validation"),
                      "- Conflicts: " + declared(opt, "conflicts"),
                      "- Requires: " + declared(opt, "requires"),
                      "- Default: " + declared(opt, "default"), ""]
    return "\n".join(lines)


def pointer_append(pointer, token):
    return pointer + "/" + str(token).replace("~", "~0").replace("/", "~1")


SCHEMA_MAPS = ("$defs", "definitions", "properties", "patternProperties", "dependentSchemas")
SCHEMA_ARRAYS = ("allOf", "anyOf", "oneOf", "prefixItems")
SCHEMA_CHILDREN = ("items", "additionalProperties", "unevaluatedProperties", "propertyNames",
                   "contains", "not", "if", "then", "else", "additionalItems", "unevaluatedItems")


def schema_nodes(schema, pointer="#", label="root"):
    # Keep exact JSON Pointer and branch identity. No flattening and no ref
    # traversal: the original JSON contains recursive/shared definitions.
    yield pointer, label, schema
    if not isinstance(schema, dict):
        return
    for key in SCHEMA_MAPS:
        if isinstance(schema.get(key), dict):
            for name, child in sorted(schema[key].items()):
                yield from schema_nodes(child, pointer_append(pointer_append(pointer, key), name), name)
    for key in SCHEMA_ARRAYS:
        if isinstance(schema.get(key), list):
            for i, child in enumerate(schema[key]):
                yield from schema_nodes(child, pointer_append(pointer_append(pointer, key), i), f"{key}[{i}]")
    for key in SCHEMA_CHILDREN:
        value = schema.get(key)
        if isinstance(value, (dict, bool)):
            yield from schema_nodes(value, pointer_append(pointer, key), key)
        elif key == "items" and isinstance(value, list):
            for i, child in enumerate(value):
                yield from schema_nodes(child, pointer_append(pointer_append(pointer, key), i), f"{key}[{i}]")


def schema_markdown(schema):
    lines = ["# cx.toml schema reference", "",
             "Generated from `cx project schema --json`. Exact JSON Pointers identify branches; "
             "oneOf variants and references are preserved, not flattened.", "",
             "Missing defaults, constraints and discriminator metadata are not inferred.", ""]
    for ptr, label, node in schema_nodes(schema):
        lines += ["## " + display(ptr), "", "- Name: " + display(label)]
        if isinstance(node, bool):
            lines += ["- Boolean schema: " + display(node), ""]
            continue
        if not isinstance(node, dict):
            lines += ["- Unrecognized schema node: " + display(node), ""]
            continue
        # Keep all non-child attributes, including vendor extensions,
        # enum/const discriminators, refs and required arrays; actual child
        # constraints appear separately at their own pointers.
        lines += ["- Default: " + declared(node, "default")]
        for key, value in sorted(node.items()):
            if key == "default":
                continue
            if key in SCHEMA_MAPS and isinstance(value, dict):
                lines.append("- " + key + " fields: " + display(list(sorted(value))))
            elif key in SCHEMA_ARRAYS and isinstance(value, list):
                lines.append("- " + key + " branches: " + display(len(value)))
            elif key in SCHEMA_CHILDREN and isinstance(value, dict):
                lines.append("- " + key + ": see child schema")
            else:
                lines.append("- " + key + ": " + display(value))
        if not node:
            lines.append("- No constraints declared in this schema node.")
        lines.append("")
    return "\n".join(lines)


def generate(cx, out):
    cli = load_command(cx, "help", "--format=json-v2")
    schema = load_command(cx, "project", "schema", "--json")
    validate(cli, schema)
    # Prepare all pages before touching output.
    artifacts = {"cli.json": json.dumps(cli, indent=2, ensure_ascii=False) + "\n",
                 "manifest.json": json.dumps(schema, indent=2, ensure_ascii=False) + "\n",
                 "cli.md": cli_markdown(cli), "manifest.md": schema_markdown(schema)}
    out.mkdir(parents=True, exist_ok=True)
    for name, content in artifacts.items():
        (out / name).write_text(content, encoding="utf-8")
    return len(cli["commands"]), sum(1 for _ in schema_nodes(schema))


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--cx", type=Path, required=True)
    p.add_argument("--out", type=Path, required=True)
    args = p.parse_args()
    commands, nodes = generate(args.cx.resolve(strict=True), args.out)
    print(f"Generated {commands} CLI commands and {nodes} manifest schema nodes")


if __name__ == "__main__":
    main()
