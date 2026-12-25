#!/usr/bin/env python3
"""Produce both real public module modes and independently import actual .cppm."""
import argparse
import json
import os
from pathlib import Path
import subprocess

def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", type=Path, required=True, help="Fresh linked CX executable or normal wrapper")
    parser.add_argument("--sdk", type=Path, required=True, help="Actual Linux CXC SDK")
    parser.add_argument("--out", type=Path, required=True, help="Owned isolated output root")
    args = parser.parse_args()
    cx, sdk, output = args.cx.resolve(), args.sdk.resolve(), args.out.resolve()
    tests = Path(__file__).resolve().parent
    source = tests.parent.parent
    compiler, loader = sdk / "bin/cxc", sdk / "sdk/usr/lib/ld-linux-x86-64.so.2"
    if not all(path.is_file() for path in (cx, compiler, loader)):
        parser.error("Fresh CX and actual Linux SDK compiler/loader required")
    output.mkdir(parents=True, exist_ok=True)
    schema = output / "entry.capnp"
    schema.write_text("""@0xabcdef1234567801;
struct Entry {
  amount @0 :UInt32;
  title @1 :Text;
  values @2 :List(UInt16);
}
""", encoding="utf-8")
    env = dict(os.environ, CX_ACTIVE_SDK=str(sdk), CX_LINUX_MODE="host-glibc")
    env["PATH"] = str(sdk / "bin") + os.pathsep + env.get("PATH", "")
    runner = [str(loader), "--library-path",
              str(sdk / "sdk/usr/lib") + ":" + str(sdk / "sdk/usr/lib/cx/lib/cxc/lib64")]
    def run(command, cwd, log):
        with log.open("wb") as stream:
            try:
                result = subprocess.run(command, cwd=cwd, env=env, stdout=stream, stderr=subprocess.STDOUT,
                                        timeout=300, check=False)
                return result.returncode
            except subprocess.TimeoutExpired:
                stream.write(b"Public generated-module phase timed out\n")
                return 124
    results = []
    for mode in ("standalone", "bound"):
        # Identical logical module name but different mode and generated body;
        # keep independent module caches to avoid mixing native BMI providers.
        cwd = output / mode
        cwd.mkdir(exist_ok=True)
        module = cwd / "entry.cppm"
        generated = run([str(cx), "interop", "capnp", "generate-module", "--from", str(schema),
                         "--namespace", "cx::test::model", "--module-mode", mode,
                         "--out", str(module), "--json"], cwd, cwd / "public-generate.log")
        compiled = linked = executed = None
        if generated == 0:
            text = module.read_text(encoding="utf-8")
            marker = text.index("export module cx.test.model;")
            assert text.startswith("module;\n") and "#include" in text[:marker]
            assert "#include" not in text[marker:] and "struct Entry" in text[marker:]
            assert ("cx_capnp" in text) == (mode == "bound")
            base = [str(compiler), "-std=c++29", "-fmodules-ts", "-O0", "-g0",
                    "-I", str(source / "support")]
            compiled = run([*base, "-x", "c++", "-c", "entry.cppm", "-o", "entry.o"],
                           cwd, cwd / "sdk-module-build.log")
            if compiled == 0:
                consumer = tests / f"generated_{mode}_module_consumer.cpp"
                native_wire = [str(source / "support/cx/model/capnp.cpp")] if mode == "bound" else []
                linked = run([*base, "-DCX_CAPNP_PUBLIC_GENERATED_MODULE=1", str(consumer),
                              "entry.o", *native_wire, "-o", "consumer"],
                             cwd, cwd / "sdk-import-link.log")
                if linked == 0:
                    executed = run([*runner, "./consumer"], cwd, cwd / "sdk-consumer-run.log")
        result = {"mode": mode, "publicGenerateExit": generated, "moduleCompileExit": compiled,
                  "consumerLinkExit": linked, "consumerRunExit": executed,
                  "generatedBytes": module.stat().st_size if generated == 0 else None,
                  "logDirectory": mode}
        results.append(result)
        print(json.dumps(result), flush=True)
    report = {"format":"cx-capnp-public-generated-modules/1", "results":results}
    (output / "module-consumers.json").write_text(json.dumps(report, indent=2)+"\n", encoding="utf-8")
    return 0 if all(all(row[k] == 0 for k in ("publicGenerateExit","moduleCompileExit",
                                              "consumerLinkExit","consumerRunExit")) for row in results) else 1

if __name__ == "__main__":
    raise SystemExit(main())
