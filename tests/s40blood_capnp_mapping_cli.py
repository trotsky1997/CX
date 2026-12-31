#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exercise the real projection, then edit copies of exactly its observed inputs."""

import json
from pathlib import Path
import shutil
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from s40blood_capnp_mapping import Collector, PRODUCER, TABLE, arguments, digest, publish, require, validate


SCHEMA = "support/cx/model/capnp_schema.hpp"
ORDER = "offset=0, line=1, column=1"
COLUMN = 'CX_LOCATION_ENTRY(column, "column")'
FAULTS = {
    # Edited file, old spelling, replacement, diagnostic fragment, diagnostic source line fragment.
    "missing-entry": (TABLE, COLUMN + ",", "", "static assertion", "count == 3"),
    "duplicate-key": (TABLE, COLUMN, 'CX_LOCATION_ENTRY(column, "line")', "static assertion", "unique_keys"),
    "empty-key": (TABLE, COLUMN, 'CX_LOCATION_ENTRY(column, "")', "static assertion", "unique_keys"),
    "embedded-nul": (TABLE, COLUMN, r'CX_LOCATION_ENTRY(column, "c\0x")', "static assertion", "unique_keys"),
    "duplicate-member": (TABLE, COLUMN, 'CX_LOCATION_ENTRY(line, "column")', "static assertion", "unique_members"),
    "unknown-member": (TABLE, COLUMN, 'CX_LOCATION_ENTRY(col, "column")', "no member", "CX_LOCATION_ENTRY(col,"),
    "new-member": (SCHEMA, ORDER, ORDER + ", length=0", "structured binding", "[offset, line, column]"),
    "inaccessible": (SCHEMA, ORDER, "offset=0, line=1; private: std::size_t column=1",
                     "inaccessible", COLUMN),
    "wrong-type": (SCHEMA, ORDER, "offset=0, line=1; unsigned column=1", "invalid implicit", COLUMN),
    "missing-input": (SCHEMA, "", None, "include file not found", "capnp_schema.hpp"),
}


def replace(path, before, after):
    source = path.read_text()
    require(source.count(before) == 1, f"ambiguous edit in {path}")
    path.write_text(source.replace(before, after))


def inputs(row):
    return json.loads(Path(row["dependencies"]).read_bytes())


def stale(row):
    try:
        validate(row)
    except ValueError as error:
        return str(error)
    raise ValueError("stale generation was considered current")


def fault(check, name):
    path, before, after, message, token = FAULTS[name]
    target = check.root / path
    original = target.read_bytes()
    try:
        if after is None:
            target.unlink()
        else:
            replace(target, before, after)
        note = check.observe(name, "schema", reject=True)
        location = note["location"]
        origin = check.root / (PRODUCER if after is None else TABLE)
        line = origin.read_text().splitlines()[location["line"] - 1]
        require(message in note["message"] and Path(location["file"]) == origin and
                token in line and 1 <= location["column"] <= len(line) + 1, (name, note, line))
        require(not (check.out / f"{name}.app").exists(), "failed generation produced an image")
        return {"case": name, "edited": path, "diagnostic": note, "sourceLine": line}
    finally:
        target.write_bytes(original)


def production(check):
    _, command = check.compile("command", ROOT / "src/capnp_command.cpp")
    required = {str(ROOT / "src/capnp_cli_schema_projection.hpp"), str(ROOT / TABLE)}
    require(required <= {row["path"] for row in command["inputs"]}, "unconnected CLI map")
    sources = [ROOT / "tests/capnp_cli_schema_projection.cpp"]
    sources.extend(ROOT / f"support/cx/model/capnp_{part}.cpp" for part in ("schema", "interface", "schema_emit"))
    objects = [check.compile(source.stem, source)[0] for source in sources]
    output = check.execute("projection", objects).decode()
    require("owning_after_ast=1 invalid_target=1" in output, output)
    return output


def changes(check, baseline):
    def mutate(name, source, before, after, expected):
        path = check.root / source
        original = path.read_bytes()
        try:
            replace(path, before, after)
            invalidated = {}
            for owner, row in baseline.items():
                if any(item["path"] == str(path) for item in inputs(row)["inputs"]):
                    invalidated[owner] = stale(row)
                else:
                    validate(row)
            observed = check.generate(name)
            changed = [k for k in baseline if baseline[k]["mapSha256"] != observed[k]["mapSha256"]]
            require(changed == expected, (name, changed, expected))
            require(list(invalidated) == (["schema"] if source == SCHEMA else ["schema", "interface"]),
                    (name, invalidated))
            return {"staleInput": invalidated, "changedMaps": changed}
        finally:
            path.write_bytes(original)

    return {
        "reorder": mutate("reorder", SCHEMA, ORDER, "offset=0, column=1, line=1", ["schema"]),
        "key": mutate("key", TABLE, COLUMN, 'CX_LOCATION_ENTRY(column, "character")',
                      ["schema", "interface"]),
        "unrelated": mutate("unrelated", SCHEMA, "max_tokens=100000", "max_tokens=100001", []),
    }


def second_owner_failure(check):
    # The schema map can still be materialized. The interface map must fail
    # in the same transaction, without publishing a partial pair.
    header = check.root / "support/cx/model/capnp_interface.hpp"
    original = header.read_bytes()
    try:
        replace(header, "    std::size_t column = 1;", "private: std::size_t column = 1;")
        try:
            check.generate("partial")
        except ValueError:
            diagnostic = json.loads((check.out / "partial-interface.diagnostics.json").read_bytes())
            require(not diagnostic["accepted"] and diagnostic["complete"] and
                    "inaccessible" in diagnostic["diagnostics"][0]["message"], diagnostic)
            require((check.out / "partial-schema-run.action.json").is_file() and
                    not (check.out / "partial.maps.json").exists() and
                    not (check.out / "partial-interface.o").exists(), "incorrect partial publication")
            return diagnostic["diagnostics"][0]
        raise ValueError("inaccessible second owner accepted")
    finally:
        header.write_bytes(original)


def main():
    parser = arguments()
    parser.add_argument("--case", choices=FAULTS, help="replay one named refusal")
    args = parser.parse_args()
    original = Collector(args)
    root = original.out / "source"
    for path in ("support/cx", "third_party/include", "examples/core-next/compat"):
        shutil.copytree(ROOT / path, root / path)
    for path in (PRODUCER, TABLE):
        (root / path).parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(ROOT / path, root / path)
    args.directory = original.out / "edits"
    check = Collector(args, root)
    result = {}
    if not args.case:
        result["projection"] = production(original)
        clean = original.generate("clean")
        baseline = check.generate("baseline")
        for owner, row in baseline.items():
            require(row["mapSha256"] == clean[owner]["mapSha256"] and
                    row["map"]["projection"] == {"offset": 17, "line": 19, "column": 23},
                    "non-deterministic or incorrect projection")
        result["edits"] = changes(check, baseline)
        shadow = root / "tools/capnp_cli_location.hpp"
        shadow.write_text('#error shadowed location map\n')
        result["shadow"] = stale(baseline["schema"])
        shadow.unlink()
        saved = digest(check.out / "baseline.maps.json")
        evidence = Path(baseline["interface"]["dependencies"])
        raw = evidence.read_bytes()
        evidence.write_bytes(raw + b" ")
        result["corrupt"] = stale(baseline["interface"])
        evidence.write_bytes(raw)
        result["secondOwnerFailure"] = second_owner_failure(check)
    result["faults"] = [fault(check, name) for name in ([args.case] if args.case else FAULTS)]
    if not args.case:
        require(saved == digest(check.out / "baseline.maps.json"), "failure replaced baseline")
        for row in baseline.values():
            validate(row)
    publish(original.out / "summary.json", result)
    print(original.out / "summary.json")


if __name__ == "__main__":
    main()
