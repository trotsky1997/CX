"""Public CLI evolution fixture; run against a freshly linked CX."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", type=Path, required=True)
    cx = parser.parse_args().cx.resolve()
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        old = root / "old.capnp"
        new = root / "new.capnp"
        out = root / "report.json"
        old.write_text('@1; struct Box { value @0 :UInt16; }', encoding="utf-8")
        new.write_text('@1; struct Box { value @0 :UInt32; }', encoding="utf-8")
        def call(*args):
            return subprocess.run([str(cx), *map(str,args)], cwd=root, capture_output=True, text=True, timeout=30)
        result = call("interop", "capnp", "evolution", "--from", old, "--against", new)
        assert result.returncode == 0, result.stdout + result.stderr
        doc = json.loads(result.stdout)
        assert doc["compatibility"] == "incompatible"
        assert [c["kind"] for c in doc["changes"]] == ["field_type_changed"]
        written = call("interop", "capnp", "evolution", "--from", old, "--against", new, "--out", out)
        assert written.returncode == 0, written.stdout + written.stderr
        assert json.loads(out.read_text(encoding="utf-8")) == doc
        missing = call("interop", "capnp", "evolution", "--from", old)
        assert missing.returncode != 0
        new.write_text("@1; struct", encoding="utf-8")
        invalid = call("interop", "capnp", "evolution", "--from", old, "--against", new, "--json")
        assert invalid.returncode != 0
        assert "new.capnp" in invalid.stdout + invalid.stderr
        invalid_option = call("interop", "capnp", "parse", "--from", old, "--against", new)
        assert invalid_option.returncode != 0
    print("PASS Capnp evolution public CLI")

if __name__ == "__main__":
    main()
