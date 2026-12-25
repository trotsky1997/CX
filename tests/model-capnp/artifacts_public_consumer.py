#!/usr/bin/env python3
"""Encode a genuine saved CX build artifact report using the actual public CLI."""
import argparse
import json
from pathlib import Path
import subprocess

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", type=Path, required=True)
    parser.add_argument("--build-output", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    cli, out = args.cx.resolve(), args.out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    # The actual build command writes progress lines before its JSON response.
    lines = args.build_output.read_text(encoding="utf-8").splitlines()
    start = next(i for i, line in enumerate(lines) if line.strip() == "{")
    response, _ = json.JSONDecoder().raw_decode("\n".join(lines[start:]))
    report = response["artifactReport"]
    assert report["format"] == "cx-build-artifacts/1" and report["ok"] is True
    assert report["artifacts"]
    # This is specifically the completed native build-report shape that the
    # frozen v17 codec rejected, not an older/minimal fixture without graph/state.
    graph = report["graph"]
    assert isinstance(graph["edgeModel"], str) and graph["edgeModel"]
    assert graph["nodes"] and graph["roots"]
    states = [item["state"] for item in report["artifacts"]]
    assert all(state in ("produced", "reused") for state in states)
    graph_nodes = len(graph["nodes"])
    dependencies = sum(len(node["dependencies"]) for node in graph["nodes"])
    source = out / "artifact-report.json"
    source.write_text(json.dumps(report), encoding="utf-8")
    def run(*command):
        result = subprocess.run([str(cli), "capnp", *map(str, command)],
                                cwd=out, text=True, capture_output=True, check=False)
        assert result.returncode == 0, result.stderr + result.stdout
        return json.loads(result.stdout) if result.stdout.strip() else None
    lengths = []
    for packed in (False, True):
        output = out / ("packed.bin" if packed else "unpacked.bin")
        flags = ["--packed"] if packed else []
        run("artifacts-encode", "--from", source, "--out", output, *flags)
        length = output.stat().st_size
        assert length > 0
        lengths.append(length)
        decoded = run("artifacts-decode", "--from", output, *flags)
        assert decoded == report
    assert (out / "unpacked.bin").read_bytes() != (out / "packed.bin").read_bytes()
    print(f"Observed actual_build_artifacts={len(report['artifacts'])} graph_nodes={graph_nodes} dependency_edges={dependencies} explicit_states={len(states)} unpacked_bytes={lengths[0]} packed_bytes={lengths[1]} json_roundtrip=2")
    return 0

if __name__ == "__main__":
    raise SystemExit(main())
