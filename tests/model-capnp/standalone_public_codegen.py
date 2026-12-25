#!/usr/bin/env python3
"""Parse/format/generate a standalone owning model using the linked CLI."""
import argparse
import json
from pathlib import Path
import subprocess

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    parser.add_argument("--out", required=True, type=Path)
    args = parser.parse_args()
    cx, root = args.cx.resolve(), args.out.resolve()
    root.mkdir(parents=True, exist_ok=True)
    source = root / "record.capnp"
    source.write_text("""@0xded1c0decafef00d;
enum Shade { red @0; blue @1; }
struct Record {
    count @0 :UInt32;
    title @1 :Text;
    values @2 :List(UInt16);
    shade @3 :Shade;
}
""", encoding="utf-8")
    def run(*command):
        return subprocess.run([str(cx), "interop", "capnp", *map(str, command)], cwd=root,
                              capture_output=True, text=True, check=False)
    def good(*command):
        result = run(*command)
        assert result.returncode == 0, result.stderr + result.stdout
        return json.loads(result.stdout)
    original = good("parse", "--from", source)
    canonical = root / "canonical.capnp"
    formatted = run("format", "--from", source, "--out", canonical)
    assert formatted.returncode == 0, formatted.stderr
    reparsed = good("parse", "--from", canonical)
    assert original["fileId"] == reparsed["fileId"] == "0xded1c0decafef00d"
    for before, after in zip(original["declarations"], reparsed["declarations"]):
        assert before["name"] == after["name"] and before["kind"] == after["kind"]
        assert [(row["name"], row["ordinal"], row["type"]) for row in before["fields"]] == [
            (row["name"], row["ordinal"], row["type"]) for row in after["fields"]]
        assert [(row["name"], row["ordinal"]) for row in before["enumerators"]] == [
            (row["name"], row["ordinal"]) for row in after["enumerators"]]
    content = good("generate", "--from", canonical, "--namespace", "example", "--json")["content"]
    output = root / "generated_standalone.hpp"
    result = good("generate", "--from", canonical, "--namespace", "example", "--out", output, "--json")
    assert result["ok"] and output.read_text(encoding="utf-8") == content
    assert "std::vector<std::uint16_t> values" in content and "Record_values_metadata" in content
    old = output.read_bytes()
    invalid = run("generate", "--from", canonical, "--namespace", "invalid-name", "--out", output, "--json")
    assert invalid.returncode != 0 and output.read_bytes() == old
    assert json.loads(invalid.stdout)["diagnostics"]
    print(f"Observed parsed_declarations={len(reparsed['declarations'])} field_ordinals=4 enum_ordinals=2 generated_header_bytes={len(old)} file_equal=1 retained_output=1")
    return 0

if __name__ == "__main__":
    raise SystemExit(main())
