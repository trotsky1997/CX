# SPDX-License-Identifier: Apache-2.0
"""Exercise Cpp2 source mapping with actual cppfront, CXC, and CXTSP binaries."""
import argparse
import json
from pathlib import Path
import subprocess

from editor_native_compiler_cli import Client

SOURCE = "main: () -> int = {\n    total: int = 9;\n    return total;\n}\n"
LOCAL_NAME = "total"
LOCAL_LINE = 1  # zero-based line in SOURCE
LOCAL_START = 4  # zero-based UTF-16 column


def run_cppfront(executable, source, generated, cxmap, directory):
    subprocess.run(
        [str(executable), str(source), "-output", str(generated), "-cx-map"],
        cwd=directory, stdout=subprocess.PIPE, stderr=subprocess.PIPE, check=True,
    )
    rows = [list(map(int, line.split())) for line in cxmap.read_text(encoding="utf8").splitlines()]
    assert isinstance(rows, list) and rows, rows
    for row in rows:
        assert isinstance(row, list) and len(row) == 2, row
        assert all(isinstance(line, int) and line >= 1 for line in row), row
    return rows


def open_documents(client, source_file, generated_file, generated_text, report):
    source_uri = source_file.as_uri()
    generated_uri = generated_file.as_uri()
    initialized = client.request("initialize", {"rootUri": client.root.as_uri(), "capabilities": {}})
    assert "capabilities" in initialized
    client.send("initialized", {})
    for uri, language, text in (
        (source_uri, "cpp2", SOURCE),
        (generated_uri, "cpp", generated_text),
    ):
        client.send("textDocument/didOpen", {"textDocument": {
            "uri": uri, "languageId": language, "version": 1, "text": text,
        }})
    initial = client.request("typeServer/getSnapshot")
    documents = {
        source_uri: {"text": SOURCE, "version": 1},
        generated_uri: {"text": generated_text, "version": 1},
    }
    imported = client.request("cx/updateCxcFacts", {
        "snapshot": initial,
        "directory": str(client.root),
        "documents": documents,
        "report": report,
    })
    assert imported["accepted"] and imported["snapshot"] > initial, imported
    return source_uri, generated_uri, imported["snapshot"]


def uri_key(uri):
    if uri.startswith("file:///") and len(uri) > 9 and uri[9] == ":":
        return uri[:8] + uri[8].lower() + uri[9:]
    return uri


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cppfront", required=True, type=Path)
    parser.add_argument("--compiler", required=True, type=Path)
    parser.add_argument("--compile-device", choices=("cpu", "gpu"), default="cpu")
    parser.add_argument("--cxtsp", required=True, type=Path)
    parser.add_argument("--runtime-include", required=True, type=Path)
    parser.add_argument("--cppfront-include", required=True, type=Path)
    parser.add_argument("--directory", required=True, type=Path)
    options = parser.parse_args()

    root = options.directory.resolve()
    root.mkdir(parents=True, exist_ok=True)
    source_file = root / "mapped_local.cpp2"
    generated_file = root / "mapped_local.cpp"
    cxmap_file = generated_file.with_suffix(".cpp.cxmap")
    source_file.write_bytes(SOURCE.encode("utf8"))
    rows = run_cppfront(options.cppfront.resolve(), source_file, generated_file, cxmap_file, root)
    generated_text = generated_file.read_bytes().decode("utf8")

    run = subprocess.run(
        [str(options.compiler.resolve()), "emit", "editor-facts", "--backend=native", f"--compile-device={options.compile_device}", "-std=c++29",
         "-I", str(options.runtime_include.resolve()),
         "-include", "cx/cpp2_native_core.hpp",
         "-I", str(options.cppfront_include.resolve()),
         str(generated_file)],
        cwd=root, stdout=subprocess.PIPE, stderr=subprocess.PIPE, check=True,
    )
    report = json.loads(run.stdout)
    if options.compile_device == "gpu":
        lookup = report["scopeLookups"]
        assert lookup["device"] == "gpu" and lookup["status"] == "computed", lookup
        assert lookup["rows"], lookup
    source_uri = source_file.as_uri()
    generated_uri = generated_file.as_uri()
    report["cpp2LineMaps"] = [{
        "originalUri": source_uri,
        "generatedUri": generated_uri,
        "lines": rows,
    }]

    client = Client(options.cxtsp.resolve(), root)
    try:
        source_uri, generated_uri, snapshot = open_documents(
            client, source_file, generated_file, generated_text, report,
        )
        start = {"line": LOCAL_LINE, "character": LOCAL_START}
        end = {"line": LOCAL_LINE, "character": LOCAL_START + len(LOCAL_NAME)}
        result = client.request("typeServer/getDeclaredType", {
            "snapshot": snapshot,
            "arg": {"uri": source_uri, "range": {"start": start, "end": end}},
        })
        assert result["kind"] == "cx.native-type/1" and result["spelling"] == "int", result
        mapping = result.get("sourceMapping")
        assert mapping and mapping["kind"] == "exact", result
        assert uri_key(mapping["originalUri"]) == uri_key(source_uri), mapping
        assert uri_key(mapping["generatedUri"]) == uri_key(generated_uri), mapping

        changed_source = SOURCE + "\n"
        client.send("textDocument/didChange", {
            "textDocument": {"uri": source_uri, "version": 2},
            "contentChanges": [{"text": changed_source}],
        })
        newer = client.request("typeServer/getSnapshot")
        assert newer > snapshot
        client.request("typeServer/getDeclaredType", {
            "snapshot": snapshot,
            "arg": {"uri": source_uri, "range": {"start": start, "end": end}},
        }, expected_error=-32802)
    finally:
        client.close()


if __name__ == "__main__":
    main()
