"""Source-only local project cases. Hand-authored facts never launch a compiler."""
import argparse
import json
import subprocess
import tempfile
from pathlib import Path


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="cx-analyzer-project-") as temporary:
        root = Path(temporary)
        source = root / "main.cpp"
        text = "int value;\n"
        source.write_text(text, encoding="utf-8")
        manifest = "[package]\nname='cx-analyzer-project-cli'\nversion='0.1.0'\ncpp=23\n[analyzer]\nenabled=true\nsemantic=true\nlowir=false\n"
        (root / "cx.toml").write_text(manifest, encoding="utf-8")
        (root / ".cx").mkdir()
        semantic = {"format": "cxc.editor-facts.v1", "unit": "unit-main", "columnUnit": "byte",
            "types": [{"id": 1, "kind": "integer", "spelling": "int"}],
            "observations": [{"file": str(source), "line": 1, "column": 5, "computed": 1, "declared": 1, "expected": 1, "expectedContext": "initializer"}]}
        collection = {"format": "cx-compile-facts/1", "context": {"target": "linux-x64", "profile": "debug", "package": "cx-analyzer-project-cli",
            "inputMaterials": [{"path": str(root / "cx.toml"), "state": "file", "text": manifest}]},
            "units": [{"status": "collected", "source": str(source), "compilerSource": str(source), "sourceText": text,
                "directory": str(root), "arguments": [str(root / "missing" / "cxc"), "-std=c++23", "-c", str(source), "-o", "main.o"], "report": semantic}]}
        (root / ".cx" / "compile_facts.json").write_text(json.dumps(collection), encoding="utf-8")
        query = root / "query.json"
        query.write_text(json.dumps({"source": str(source), "offset": 4, "version": 0, "snapshot": 0}), encoding="utf-8")
        command = [args.cx, "inspect", "analyzer", "query", "--project", "--root", str(root), "--target", "linux-x64", "--query", str(query), "--json"]
        result = subprocess.run(command, capture_output=True, text=True, check=True)
        report = json.loads(result.stdout)
        assert report["compilerExecuted"] is False
        assert report["scope"] == "translation-unit"
        assert report["units"][0]["query"]["observations"][0]["computed"]["spelling"] == "int"
        mismatch = subprocess.run(command + ["--profile", "release"], capture_output=True, text=True)
        assert mismatch.returncode != 0 and "analyzer_context" in mismatch.stdout
        (root / "cx.toml").write_text(manifest + "# configuration changed\n", encoding="utf-8")
        stale = subprocess.run(command, capture_output=True, text=True)
        assert stale.returncode == 2 and json.loads(stale.stdout)["status"] == "stale"
        # Refresh is rejected before an argv can be used from the old configuration.
        refresh = subprocess.run(command + ["--refresh"], capture_output=True, text=True)
        assert refresh.returncode != 0 and "analyzer_context" in refresh.stdout


if __name__ == "__main__":
    main()
