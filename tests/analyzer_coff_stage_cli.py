# SPDX-License-Identifier: Apache-2.0
"""Exercise CxAanalyzer with link identities and LowIR facts emitted by CXC."""
import argparse
import json
import subprocess
from pathlib import Path


def output(*args):
    return json.loads(subprocess.check_output([str(arg) for arg in args], text=True))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--stage", type=Path, required=True)
    parser.add_argument("--fixture", type=Path, required=True)
    parser.add_argument("--analyzer", type=Path, required=True)
    parser.add_argument("--directory", type=Path, required=True)
    options = parser.parse_args()
    directory = options.directory.resolve()
    directory.mkdir(parents=True, exist_ok=True)
    subprocess.check_call([str(options.fixture.resolve()), str(directory)])

    archive_inputs = directory / "archive-inputs.txt"
    archive_inputs.write_text("root.obj\nlibrary.lib\n", encoding="utf8")
    archive = output(options.stage, "coff-archive-link", "--device", "cpu", archive_inputs)
    assert len(archive["extractions"]) == 2

    native_inputs = directory / "native-inputs.txt"
    native_inputs.write_text("root.obj\nneeded.obj\nsecond.obj\n", encoding="utf8")
    linkage = output(options.stage, "coff-link-symbols", "--device", "cpu", native_inputs)

    lowir = {
        "entry": """declare function @needed() -> i32
function @entry() -> i32 {
  block ^entry:
    %result = call i32 @needed()
    return i32 %result
}
""",
        "needed": """declare function @second() -> i32
function @needed() -> i32 {
  block ^entry:
    %result = call i32 @second()
    return i32 %result
}
""",
        "second": """global @shared : i32 = 0
function @second() -> i32 {
  block ^entry:
    store i32 7, @shared
    return i32 1
}
""",
    }
    facts = {}
    files = []
    for name, source in lowir.items():
        input_file = directory / (name + ".lowir")
        fact_file = directory / (name + ".json")
        input_file.write_text(source, encoding="utf8")
        report = output(options.stage, "lowir-facts", "--device", "cpu", input_file)
        fact_file.write_text(json.dumps(report), encoding="utf8")
        facts[name] = report["interproceduralEffects"]
        files.extend(["--facts", str(fact_file)])

    def reference(name, object_index, binding, material_index, symbol):
        candidates = [
            row for row in linkage["candidates"]
            if row["name"] == name and row["object"] == object_index
            and row["binding"] == binding
        ]
        assert len(candidates) == 1
        return {
            "materialId": f"material-{material_index}",
            "symbol": symbol,
            "object": object_index,
            "nativeSymbol": candidates[0]["symbol"],
        }

    entry_symbol = facts["entry"]["functions"][0]["symbol"]
    request = {
        "kind": "ctuEffects",
        "materialId": "material-1",
        "symbol": entry_symbol,
        "coffLinks": {
            "linkReport": linkage,
            "mappings": [
                reference("needed", 0, "undefined", 1,
                          facts["entry"]["calls"][0]["callee"]),
                reference("needed", 1, "strong", 2,
                          facts["needed"]["functions"][0]["symbol"]),
                reference("second", 1, "undefined", 2,
                          facts["needed"]["calls"][0]["callee"]),
                reference("second", 2, "strong", 3,
                          facts["second"]["functions"][0]["symbol"]),
            ],
        },
    }
    query_file = directory / "query.json"
    query_file.write_text(json.dumps(request), encoding="utf8")
    result = output(options.analyzer, "query", *files, "--query", query_file, "--json")
    assert len(result["nativeLinkCoverage"]["linkEdges"]) == 2
    assert result["functions"][0]["effects"]["mayWriteNonlocalMemory"] is True
    assert result["functions"][0]["symbol"] == entry_symbol


if __name__ == "__main__":
    main()
