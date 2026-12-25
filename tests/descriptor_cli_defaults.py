#!/usr/bin/env python3
"""Public layout/DynamicCodec fixture consumes an actual typed descriptor-generated schema."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile

def main():
    cli = argparse.ArgumentParser()
    cli.add_argument("--cx", type=Path, required=True)
    cli.add_argument("--schema", type=Path, required=True)
    opts = cli.parse_args()
    cx, schema = opts.cx.resolve(), opts.schema.resolve()
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        def run(*args):
            result = subprocess.run([str(cx), "interop", "capnp", *map(str, args)], cwd=root, text=True,
                                    capture_output=True, check=False)
            assert result.returncode == 0, result.stderr + result.stdout
            return json.loads(result.stdout)
        layout = run("layout", "--from", schema)
        assert layout["fileId"] == "0xabcdef1234567890"
        fields = {row["name"]: row["fields"] for row in layout["structures"]}
        assert set(fields) == {"Parent", "Child"}
        assert [row["ordinal"] for row in fields["Parent"]] == [0, 1]
        assert [row["ordinal"] for row in fields["Child"]] == [0, 1]
        assert fields["Parent"][0]["typeDeclaration"] == "Child"
        assert fields["Parent"][0]["pointerIndex"] == 0
        assert fields["Parent"][1]["pointerIndex"] == 1
        assert fields["Child"][0]["name"] == "id"
        assert fields["Child"][0]["defaultExplicit"] and fields["Child"][0]["defaultBits"] == 7
        assert not fields["Child"][1]["defaultExplicit"]
        source = root / "model.json"
        source.write_text(json.dumps({"item":{"label":"one"},"children":[{"id":8,"label":"two"},{}]}), encoding="utf-8")
        binary = root / "message.bin"
        run("dynamic-encode", "--from", schema, "--type", "Parent", "--data", source, "--out", binary, "--json")
        output = run("dynamic-decode", "--from", schema, "--type", "Parent", "--data", binary)
        assert output == {"item":{"id":7,"label":"one"},"children":[{"id":8,"label":"two"},{"id":7,"label":None}]}
        print(f"Observed descriptor_layouts={len(fields)} public_ordinals=4 explicit_default=7 composite_items=2 wire_bytes={binary.stat().st_size} decoded_child_defaults=2 null_pointer=1")
    return 0

if __name__ == "__main__":
    raise SystemExit(main())
