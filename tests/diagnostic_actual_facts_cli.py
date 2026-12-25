#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Run the actual hosted CXC producer and the narrow CX host consumer."""
import argparse
import json
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--consumer", type=Path, required=True)
    parser.add_argument("--strict", action="store_true", help="use the real hosted Strict frontend")
    parser.add_argument("--directory", type=Path, help="preserve actual artifacts here")
    args = parser.parse_args()
    compiler = args.compiler.resolve()
    consumer = args.consumer.resolve()
    with TemporaryDirectory() as tmp:
        root = args.directory.resolve() if args.directory else Path(tmp)
        root.mkdir(parents=True,exist_ok=True)
        source = root / "actual.cpp"
        source.write_text('void publish(int);\nvoid f() {\n\t/* 計 */ publish("bad");\n}\n',encoding="utf-8")
        facts = root / "actual.jsonl"
        run = subprocess.run([str(compiler), *(["--backend=gcc","--strict"] if args.strict else []), "-std=c++29", "-fsyntax-only",
                              "-fcx-diagnostic-facts=" + str(facts), str(source)],
                             cwd=root, capture_output=True, timeout=120)
        assert run.returncode != 0 and facts.is_file() and facts.stat().st_size, run.stderr
        raw = root / "actual.stderr"
        raw.write_bytes(run.stderr)
        result = subprocess.run([str(consumer), str(source), str(facts), str(raw)], check=True,capture_output=True, timeout=30)
        (root/"consumed.json").write_bytes(result.stdout)
        product = json.loads(result.stdout)
        primary, = [r for r in product["diagnostics"] if r.get("code")=="CX4004" and r.get("classification")=="frontend"]
        records = [json.loads(line) for line in facts.read_text().splitlines()]
        record, = [r for r in records if r["ordinal"]==primary["frontendOrdinal"]]
        location=record["location"]
        assert (Path(location["file"]).resolve(),location["line"],location["column"],location["columnUnit"]) == (
                source,primary["frontendLocation"]["line"],primary["frontendLocation"]["column"],"byte")
        fact, = [f for f in record["facts"] if f.get("kind")=="conversion"]
        assert (primary["actual"],primary["expected"])==(fact["actualType"],fact["expectedType"])
        assert primary["code"] in product["terminal"] and primary["title"] in product["terminal"]
        assert raw.read_bytes()==run.stderr and run.returncode!=0
        decoy=root/"message-only.cpp"; decoy_facts=root/"message-only.jsonl"; decoy_stderr=root/"message-only.stderr"
        decoy.write_text('#error invalid conversion from const char* to int; deleted copy; publish\n')
        raw_decoy=subprocess.run([compiler,*(["--backend=gcc","--strict"] if args.strict else []),
                 "-std=c++29","-fsyntax-only","-fcx-diagnostic-facts="+str(decoy_facts),decoy],
                 cwd=root,capture_output=True,timeout=120)
        assert raw_decoy.returncode!=0 and b"#error" in raw_decoy.stderr
        decoy_stderr.write_bytes(raw_decoy.stderr)
        observed=subprocess.check_output([consumer,decoy,decoy_facts,decoy_stderr,"message-only"])
        (root/"message-only-consumed.json").write_bytes(observed)
        assert "#error" in json.loads(observed)["terminal"]
        print("actual hosted CXC conversion, identical text fallback, and #error same-name negative PASS")


if __name__ == "__main__":
    main()
