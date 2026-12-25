"""Source-only CLI cases; these explicit micro-facts are not compiler output evidence."""
import argparse
import json
import subprocess
import tempfile
from pathlib import Path


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True)
    parser.add_argument("--cxanalyzer", required=True)
    args = parser.parse_args()
    request = {
        "format": "cx-analyzer-request/1", "snapshot": 5,
        "documents": [{"source": "unit.cpp", "text": "int value;\n", "version": 1}],
        "reports": [{"material": "hand-authored-unit-fixture", "report": {
            "format": "cxc.editor-facts.v1", "unit": "unit", "columnUnit": "byte",
            "types": [{"id": 7, "spelling": "int", "kind": "integer"}],
            "observations": [{"file": "unit.cpp", "line": 1, "column": 5, "computed": 7}],
        }}],
        "query": {"source": "unit.cpp", "offset": 4, "version": 1, "snapshot": 5},
    }
    with tempfile.TemporaryDirectory(prefix="cx-analyzer-") as directory:
        material = Path(directory, "request.json")
        material.write_text(json.dumps(request), encoding="utf-8")
        for executable in ([args.cx, "inspect", "analyzer"], [args.cxanalyzer]):
            result = subprocess.run(executable + ["query", "--from", str(material), "--root", directory, "--json"], capture_output=True, text=True, check=True)
            value = json.loads(result.stdout)
            assert value["status"] == "available"
            assert value["observations"][0]["computed"]["reportTypeId"] == 7
            capability = subprocess.run(executable + ["capabilities", "--json"], capture_output=True, text=True, check=True)
            assert json.loads(capability.stdout)["fullCppChecker"] is False
        request["reports"].append({"report": [{"schema": "cxc.diagnostic-facts.v1", "kind": "diagnostic", "severity": "error",
            "location": {"file": "unit.cpp", "line": 1, "column": 5, "columnUnit": "byte"},
            "facts": [{"kind": "conversion", "actualType": "const char*", "expectedType": "int"}]}]})
        material.write_text(json.dumps(request), encoding="utf-8")
        result = subprocess.run([args.cxanalyzer, "typecheck", "--from", str(material), "--root", directory, "--json"], capture_output=True, text=True)
        assert result.returncode == 1
        assert json.loads(result.stdout)["diagnostics"][0]["provider"] == "CxAanalyzer"


if __name__ == "__main__":
    main()
