#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Run the actual hosted CXC producer and the narrow CX host consumer."""
import argparse
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--consumer", type=Path, required=True)
    args = parser.parse_args()
    compiler = args.compiler.resolve()
    consumer = args.consumer.resolve()
    with TemporaryDirectory() as tmp:
        root = Path(tmp)
        source = root / "actual.cpp"
        source.write_text('void publish(int);\nvoid f() { publish("bad"); }\n', encoding="ascii")
        facts = root / "actual.jsonl"
        run = subprocess.run([str(compiler), "-std=c++29", "-fsyntax-only",
                              "-fcx-diagnostic-facts=" + str(facts), str(source)],
                             cwd=root, capture_output=True, timeout=120)
        assert run.returncode != 0 and facts.is_file() and facts.stat().st_size, run.stderr
        raw = root / "actual.stderr"
        raw.write_bytes(run.stderr)
        subprocess.run([str(consumer), str(source), str(facts), str(raw)], check=True, timeout=30)
        print("actual hosted CXC conversion producer and CX consumer PASS")


if __name__ == "__main__":
    main()
