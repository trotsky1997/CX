#!/usr/bin/env python3
"""Run independent ordinary Capnp public acceptance on a caller-selected fresh CX."""
import argparse
import json
from pathlib import Path
import subprocess
import sys

def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", type=Path, required=True,
                        help="Newly linked CX executable or its normal SDK wrapper")
    parser.add_argument("--build-output", type=Path, required=True,
                        help="Previously observed successful native build response containing artifactReport")
    parser.add_argument("--out", type=Path, required=True,
                        help="Owned output directory for per-phase logs and generated input/output")
    opts = parser.parse_args()
    cx, build_output, output = opts.cx.resolve(), opts.build_output.resolve(), opts.out.resolve()
    if not cx.is_file() or not build_output.is_file():
        parser.error("CX executable and genuine build output are required")
    output.mkdir(parents=True, exist_ok=True)
    tests = Path(__file__).resolve().parent
    # These are existing registered/source-ready test units. Each exercises
    # ordinary caller-owned local files; no execution permission flag is added.
    phases = [
        ("schema", tests / "capnp_schema_cli.py", []),
        ("extended", tests / "capnp_extended_cli.py", []),
        ("evolution", tests / "capnp_evolution_cli.py", []),
        ("native-generator-plan", tests / "native_capnp_plan_cli.py", []),
        ("standalone-generated-header", tests / "model-capnp/standalone_public_codegen.py",
         ["--out", str(output / "generated-header")]),
        ("actual-artifact-report", tests / "model-capnp/artifacts_public_consumer.py",
         ["--build-output", str(build_output), "--out", str(output / "artifact-frames")]),
    ]
    results = []
    for phase, script, more in phases:
        command = [sys.executable, "-I", str(script), "--cx", str(cx), *more]
        log = output / (phase + ".log")
        with log.open("wb") as stream:
            try:
                completed = subprocess.run(command, cwd=output, stdout=stream, stderr=subprocess.STDOUT,
                                           timeout=180, check=False)
                status = completed.returncode
            except subprocess.TimeoutExpired:
                status = 124
                stream.write(b"Acceptance phase timed out\n")
        results.append({"phase": phase, "exitCode": status, "log": log.name})
        print(f"{phase}: exit={status} log={log.name}", flush=True)
    # A report is not a version assertion: the caller supplies the actual
    # binary from their build. A nonzero phase remains a failure.
    report = {"format": "cx-capnp-current-acceptance/1",
              "results": results, "publicPhasesPassed": sum(r["exitCode"] == 0 for r in results),
              "publicPhasesTotal": len(results),
              "nativeConsumerPending": ["generated-header", "artifact-frames"],
              "generatorMaterializationPending": True}
    (output / "acceptance.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(report), flush=True)
    return 0 if all(r["exitCode"] == 0 for r in results) else 1

if __name__ == "__main__":
    raise SystemExit(main())
