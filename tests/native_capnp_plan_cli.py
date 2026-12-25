#!/usr/bin/env python3
"""Read-only public builtin Capnp generator plan on ordinary project sources."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    args = parser.parse_args()
    executable = args.cx.resolve()
    with tempfile.TemporaryDirectory(prefix="cx-capnp-plan-") as directory:
        root = Path(directory)
        schemas = root / "schemas"
        schemas.mkdir()
        source = schemas / "person.capnp"
        source.write_text('@0xbad0bad0bad0bad1; using Common = import "common.capnp"; struct Person { row @0 :Common.Row; }', encoding="utf-8")
        (schemas / "common.capnp").write_text('@0xbad0bad0bad0bad2; struct Row { value @0 :UInt16; }', encoding="utf-8")
        config = {"input":"schemas/person.capnp", "stem":"generated/person",
                  "namespace":"sample", "module":"sample.person", "mode":"bound",
                  "configuration":"Debug"}
        outputs = ["Debug/generated/person.hpp", "Debug/generated/person.cppm"]
        spec = {"actions":[{"id":"person", "builtin":"capnp", "capnp":config, "outputs":outputs}]}
        declaration = root / "generator.json"
        declaration.write_text(json.dumps(spec), encoding="utf-8")
        def plan(*more):
            return subprocess.run([str(executable), "project", "generate", "plan", "--root", str(root), "--from",
                                   str(declaration), *more], cwd=root, text=True, capture_output=True, check=False)
        result = plan()
        assert result.returncode == 0, result.stderr + result.stdout
        report = json.loads(result.stdout)
        assert report["schema"] == "cx-generated-plan/1"
        action = report["actions"][0]
        assert action["id"] == "person" and action["builtin"] == "capnp"
        assert action["program"] == "cx:builtin-capnp" and action["arguments"] == []
        assert action["capnp"]["mode"] == "bound"
        assert set(action["inputs"]) == {"schemas/person.capnp", "schemas/common.capnp"}
        assert action["outputs"] == outputs
        assert report["outputs"] == [{"path":path,"action":"person"} for path in outputs]
        assert not (root/"Debug").exists()
        file = root / "plan.json"
        written = plan("--out", str(file))
        assert written.returncode == 0, written.stderr + written.stdout
        assert json.loads(file.read_text(encoding="utf-8")) == report
        old = file.read_bytes()
        spec["actions"][0]["outputs"] = ["Debug/generated/person.hpp"]
        declaration.write_text(json.dumps(spec), encoding="utf-8")
        invalid = plan("--out", str(file))
        assert invalid.returncode != 0
        assert file.read_bytes() == old and not (root/"Debug").exists()
        print("Observed builtin_actions=1 imported_inputs=2 declared_outputs=2 bound_mode=1 no_external_program=1 file_equal=1 undeclared_output_rejected=1 materialized=0")
    return 0

if __name__ == "__main__":
    raise SystemExit(main())
