#!/usr/bin/env python3
"""Compile and run independent SDK consumers of fresh public acceptance outputs."""
import argparse
import json
import os
from pathlib import Path
import subprocess

def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--sdk", type=Path, required=True, help="Actual recovered CXC SDK root")
    parser.add_argument("--acceptance-dir", type=Path, required=True, help="Fresh public acceptance output directory")
    parser.add_argument("--out", type=Path, required=True, help="Separate owned compiler/consumer output directory")
    args = parser.parse_args()
    sdk, public, output = args.sdk.resolve(), args.acceptance_dir.resolve(), args.out.resolve()
    tests = Path(__file__).resolve().parent
    source = tests.parent
    compiler = sdk / "bin/cxc"
    loader = sdk / "sdk/usr/lib/ld-linux-x86-64.so.2"
    if not compiler.is_file() or not loader.is_file():
        parser.error("An existing actual Linux SDK compiler and loader are required")
    receipt = json.loads((public / "acceptance.json").read_text(encoding="utf-8"))
    if receipt["format"] != "cx-capnp-current-acceptance/1":
        parser.error("Expected the fresh public acceptance report")
    status = {result["phase"]: result["exitCode"] for result in receipt["results"]}
    if status.get("standalone-generated-header") != 0 or status.get("actual-artifact-report") != 0:
        parser.error("Both genuine public producer phases must have passed")
    header = public / "generated-header/generated_standalone.hpp"
    artifacts = public / "artifact-frames"
    inputs = [artifacts / name for name in ("artifact-report.json", "unpacked.bin", "packed.bin")]
    if any(not path.is_file() or path.stat().st_size == 0 for path in [header, *inputs]):
        parser.error("Actual generated header and real public artifact report/frames are required")
    output.mkdir(parents=True, exist_ok=True)
    env = dict(os.environ, CX_ACTIVE_SDK=str(sdk), CX_LINUX_MODE="host-glibc")
    env["PATH"] = str(sdk / "bin") + os.pathsep + env.get("PATH", "")
    compile_base = [str(compiler), "-std=c++29", "-O0", "-g0"]
    runner = [str(loader), "--library-path",
              str(sdk / "sdk/usr/lib") + ":" + str(sdk / "sdk/usr/lib/cx/lib/cxc/lib64")]
    phases = [
        ("generated-header", ["-I", str(header.parent),
                              str(tests / "model-capnp/standalone_public_codegen_consumer.cpp")], []),
        ("artifact-frames", ["-I", str(source / "support"), "-I", str(source / "src"),
                             "-I", str(source), "-I", str(tests / "model-capnp"),
                             "-isystem", str(source / "third_party/include"),
                             str(tests / "model-capnp/artifacts_unit.cpp"),
                             str(source / "src/capnp_artifacts.cpp"),
                             str(source / "support/cx/model/capnp.cpp")],
         list(map(str, inputs))),
    ]
    def run(command, log):
        with log.open("wb") as stream:
            try:
                result = subprocess.run(command, stdout=stream, stderr=subprocess.STDOUT,
                                        cwd=output, env=env, check=False, timeout=300)
                return result.returncode
            except subprocess.TimeoutExpired:
                stream.write(b"SDK consumer phase timed out\n")
                return 124
    results = []
    for phase, flags, arguments in phases:
        binary = output / (phase + "-consumer")
        compile_log = output / (phase + "-build.log")
        runtime_log = output / (phase + "-run.log")
        compiled = run([*compile_base, *flags, "-o", str(binary)], compile_log)
        runtime = run([*runner, str(binary), *arguments], runtime_log) if compiled == 0 else None
        results.append({"phase": phase, "compileExitCode": compiled, "runExitCode": runtime,
                        "compileLog": compile_log.name,
                        "runLog": runtime_log.name if runtime is not None else None})
        print(f"{phase}: compile={compiled} run={runtime}", flush=True)
    report = {"format": "cx-capnp-current-sdk-consumers/1", "results": results,
              "actualPassed": sum(r["compileExitCode"] == 0 and r["runExitCode"] == 0 for r in results),
              "total": len(results)}
    (output / "sdk-consumers.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(report), flush=True)
    return 0 if report["actualPassed"] == report["total"] else 1

if __name__ == "__main__":
    raise SystemExit(main())
