# SPDX-License-Identifier: Apache-2.0
"""Opt-in Linux integration test of the local CX/CXC CUDA analyzer path."""
import argparse
import json
import subprocess
import sys
import tempfile
from pathlib import Path

from editor_native_compiler_cli import Client


SOURCE = """int item = 7;
long promote(int input) { long result = input; return result; }
int main() { return promote(item) == 7 ? 0 : 1; }
"""


def toml_string(value):
    return json.dumps(str(value), ensure_ascii=False)


def run_json(command, root, timeout):
    try:
        result = subprocess.run(command, cwd=root, capture_output=True,
                                text=True, encoding="utf-8", timeout=timeout)
    except subprocess.TimeoutExpired as error:
        raise AssertionError(f"Timed out after {timeout}s: {command}") from error
    if result.returncode != 0:
        raise AssertionError(
            f"Command failed ({result.returncode}): {command}\n"
            f"stdout:\n{result.stdout}\nstderr:\n{result.stderr}")
    try:
        return json.loads(result.stdout)
    except json.JSONDecodeError as error:
        raise AssertionError(f"Invalid JSON from {command}: {result.stdout}\n{result.stderr}") from error


def read_json(file):
    with file.open(encoding="utf-8") as stream:
        return json.load(stream)


def require_computed_gpu_facts(collection, source):
    assert collection["format"] == "cx-compile-facts/1", collection
    units = [unit for unit in collection["units"]
             if Path(unit["source"]).resolve() == source]
    assert units, "No compile facts for the project source"
    for unit in units:
        assert unit["status"] == "collected", unit
        report = unit["report"]
        assert report["format"] == "cxc.editor-facts.v1", report
        for name in ("scopeLookups", "typeShapeQueries"):
            facts = report[name]
            assert facts["device"] == "gpu", (name, facts)
            assert facts["status"] == "computed", (name, facts)
            assert facts["rows"], (name, facts)


def require_gpu_execution(report, source):
    unit = next(unit for unit in report["units"] if Path(unit["source"]).resolve() == source)
    for name in ("scopeLookups", "typeShapeQueries"):
        execution = unit["semanticExecution"][name]
        assert execution["requested"] == execution["device"] == "gpu", (name, execution)
        assert execution["status"] == "computed", (name, execution)
    lexical = unit["semanticExecution"].get("lexicalAnalysis")
    if lexical:
        assert lexical["device"] == "gpu" and lexical["gpuFiles"] >= 1, lexical


def exercise_cxtsp(executable, root, source, context):
    client = Client(executable, root)
    uri = source.as_uri()
    try:
        client.request("initialize", {"rootUri": root.as_uri(), "capabilities": {}})
        client.send("initialized", {})
        client.send("textDocument/didOpen", {"textDocument": {
            "uri": uri, "languageId": "cpp", "version": 1, "text": SOURCE,
        }})
        selected = client.request("cx/selectProjectContext", {
            "source": uri, "target": context["target"], "configuration": context["profile"],
            "snapshot": client.request("typeServer/getSnapshot"),
        })
        assert selected["selected"], selected
        refreshed = client.request("cx/refreshProjectFacts", {
            "snapshot": client.request("typeServer/getSnapshot"),
            "textDocument": {"uri": uri, "version": 1},
        })
        assert refreshed["status"] == "accepted" and refreshed["compilerExecuted"], refreshed
        point = {"line": 0, "character": SOURCE.index("item") + 1}
        type_result = client.request("typeServer/getDeclaredType", {
            "snapshot": refreshed["snapshot"],
            "arg": {"uri": uri, "range": {"start": point, "end": point}},
        })
        assert type_result and type_result["spelling"] == "int", type_result
        graph = client.request("cx/nativeTypeGraph", {
            "snapshot": refreshed["snapshot"], "typeId": type_result["reportTypeId"],
        })
        shapes = graph["typeShapeQueries"]
        assert shapes["device"] == "gpu" and shapes["status"] == "computed", shapes
    finally:
        client.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", required=True, type=Path)
    parser.add_argument("--cxc-cuda", required=True, type=Path)
    parser.add_argument("--cxtsp", type=Path)
    parser.add_argument("--directory", required=True, type=Path,
                        help="Local workspace directory for the test project")
    parser.add_argument("--timeout", type=float, default=120,
                        help="Timeout in seconds for each CX invocation")
    options = parser.parse_args()
    if sys.platform != "linux":
        parser.error("This opt-in test requires Linux")
    if options.timeout <= 0:
        parser.error("--timeout must be positive")
    cx = options.cx.resolve(strict=True)
    compiler = options.cxc_cuda.resolve(strict=True)
    workspace = options.directory.resolve()
    workspace.mkdir(parents=True, exist_ok=True)
    # Keep the real project and its generated reports available to the caller.
    root = Path(tempfile.mkdtemp(prefix="cx-analyzer-cuda-", dir=workspace))
    source = root / "src" / "main.cpp"
    source.parent.mkdir()
    source.write_text(SOURCE, encoding="utf-8")
    manifest = (
        "[package]\n"
        "name = 'cx-analyzer-cuda-cli'\n"
        "version = '0.1.0'\n"
        "cpp = 23\n"
        "[analyzer]\n"
        "enabled = true\n"
        "semantic = true\n"
        "compile-device = 'gpu'\n"
        f"compiler = {toml_string(compiler)}\n"
        "lowir = false\n"
    )
    (root / "cx.toml").write_text(manifest, encoding="utf-8")

    run_json([str(cx), "check", "--json"], root, options.timeout)
    facts_path = root / ".cx" / "compile_facts.json"
    collection = read_json(facts_path)
    require_computed_gpu_facts(collection, source)
    project_report = read_json(root / ".cx" / "analyzer.json")
    require_gpu_execution(project_report, source)

    analysis = run_json([str(cx), "inspect", "analyzer", "analyze", "--project", "--refresh", "--json"],
                        root, options.timeout)
    assert analysis["compilerExecuted"], analysis
    require_gpu_execution(analysis, source)
    if options.cxtsp:
        exercise_cxtsp(options.cxtsp.resolve(), root, source, collection["context"])


if __name__ == "__main__":
    main()
