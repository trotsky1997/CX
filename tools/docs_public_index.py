#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Convert public-only CX doc api.json into a versioned module/symbol index.

This is a projection of compiler-produced declarations, not an AST extractor.
Do not treat a source lookup or an editor fact stream as export evidence.
"""
import argparse
import json
from pathlib import Path, PurePosixPath
from urllib.parse import quote, urlsplit


class IndexError(ValueError):
    pass


def require(condition, message):
    if not condition:
        raise IndexError(message)


def string(value, field):
    require(isinstance(value, str) and bool(value.strip()), f"missing or invalid {field}")
    return value


def rows(value, field):
    require(isinstance(value, list) and all(isinstance(x, dict) for x in value),
            f"invalid {field}")
    return value


def nullable_string(value):
    return value if isinstance(value, str) and value.strip() else None


def source_coordinate(row, source_base):
    path = nullable_string(row.get("sourcePath"))
    line = row.get("line")
    if path is None or type(line) is not int or line < 1 or line > 2**53 - 1:
        return {"path": None, "line": None, "url": None, "status": "unknown"}
    posix = PurePosixPath(path)
    require(not posix.is_absolute() and "\\" not in path and ":" not in path
            and not any(ord(ch) < 32 or ord(ch) == 127 for ch in path)
            and all(part not in ("..", ".", "") for part in path.split("/")),
            "sourcePath must be a clean repository-relative path")
    link = None if source_base is None else source_base + "/" + quote(path, safe="/") + "#L" + str(line)
    return {"path": path, "line": line, "url": link, "status": "reported"}


def public_index(api, *, source_base=None):
    require(isinstance(api, dict) and type(api.get("schema")) is int
            and api["schema"] == 1 and api.get("analysis") == "clang-ast",
            "expected compiler-produced CX doc schema 1 (clang-ast), not a lexical or editor report")
    require(api.get("private") is False, "refusing private or unspecified API surface")
    target = string(api.get("target"), "target")
    compiler = api.get("compiler")
    require(isinstance(compiler, dict), "missing compiler provenance")
    compiler_version = string(compiler.get("version"), "compiler.version")
    if source_base is not None:
        url = urlsplit(source_base)
        require(source_base.startswith("https://") and "\\" not in source_base and
                "?" not in source_base and "#" not in source_base and
                not any(ch.isspace() or ord(ch) < 32 or ord(ch) == 127 for ch in source_base) and
                url.scheme == "https" and bool(url.hostname) and
                not url.username and not url.password and not url.query and not url.fragment,
                "source base must be an HTTPS revision-qualified directory URL")
        source_base = source_base.rstrip("/")
    packages = {}
    for package in rows(api.get("packages"), "packages"):
        package_id = string(package.get("id"), "package.id")
        require(package_id not in packages, "duplicate package id")
        modules = package.get("modules")
        require(isinstance(modules, list), "missing public package module list")
        modules = [string(m, "package.modules[]") for m in modules]
        require(len(set(modules)) == len(modules), "duplicate package module")
        packages[package_id] = {
            "id": package_id,
            "name": string(package.get("name"), "package.name"),
            "version": string(package.get("version"), "package.version"),
            "modules": {m: {"name": m, "symbols": {}} for m in modules},
        }

    identifiers = set()
    anchors = set()
    for row in rows(api.get("symbols"), "symbols"):
        require(type(row.get("exported")) is bool, "missing explicit export evidence")
        if not row["exported"]:
            continue
        package_id = string(row.get("package"), "symbol.package")
        name = string(row.get("module"), "symbol.module")
        require(package_id in packages and name in packages[package_id]["modules"],
                "exported symbol not in a declared public module")
        qualified = string(row.get("qualified"), "symbol.qualified")
        usr = string(row.get("usr"), "symbol.usr")
        anchor = string(row.get("anchor"), "symbol.anchor")
        # The renderer preserves this exact fragment identity. Match its
        # whitespace/control grammar before publishing an unusable index.
        require(not any(ch.isspace() or ord(ch) in (127, 0xFEFF) or ord(ch) < 32
                        for ch in anchor), "invalid overload anchor")
        key = package_id, name, qualified, usr
        require(key not in identifiers and anchor not in anchors, "duplicate symbol identity or anchor")
        identifiers.add(key)
        anchors.add(anchor)
        module = packages[package_id]["modules"][name]
        group = module["symbols"].setdefault(qualified, {"qualified": qualified, "overloads": []})
        group["overloads"].append({
            "usr": usr,
            "anchor": anchor,
            "kind": string(row.get("kind"), "symbol.kind"),
            "signature": nullable_string(row.get("signature")),
            "type": nullable_string(row.get("type")),
            "comment": nullable_string(row.get("comment")),
            "source": source_coordinate(row, source_base),
        })

    output = []
    for package_id in sorted(packages):
        package = packages[package_id]
        modules = []
        for name, module in sorted(package.pop("modules").items()):
            groups = []
            for _, group in sorted(module["symbols"].items()):
                group["overloads"].sort(key=lambda item: item["usr"])
                groups.append(group)
            modules.append({"name": name, "symbols": groups,
                            "status": "observed" if groups else "no-symbols-emitted"})
        output.append({**package, "modules": modules})
    return {
        "format": "cx-public-symbol-index/1",
        "provenance": {"analysis": api["analysis"], "target": target,
                       "compilerVersion": compiler_version, "private": False,
                       "sourceBase": source_base},
        "packages": output,
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("api", type=Path)
    parser.add_argument("--source-base", help="repository browse URL pinned to the input source revision")
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    try:
        result = public_index(json.loads(args.api.read_text(encoding="utf-8")),
                              source_base=args.source_base)
        # Refuse replacement, including symlinks, so a failed regeneration does not
        # make an older public reference look like a successful new one.
        with args.out.open("x", encoding="utf-8") as output:
            json.dump(result, output, ensure_ascii=False, indent=2)
            output.write("\n")
    except (OSError, IndexError, json.JSONDecodeError) as e:
        parser.exit(1, f"docs_public_index: {e}\n")


if __name__ == "__main__":
    main()
