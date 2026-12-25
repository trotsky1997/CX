"""Independently parse actual native record and counter output, never emulate."""
import json
import pathlib
import subprocess
import sys

def main(executable):
    run = subprocess.run([str(pathlib.Path(executable).resolve())], capture_output=True, text=True, timeout=30)
    print(run.stdout, end="")
    print(run.stderr, end="", file=sys.stderr)
    assert run.returncode == 0, run.returncode
    lines = [json.loads(line) for line in run.stdout.splitlines()]
    assert len(lines) == 2, lines
    event, counters = lines
    assert event["category"] == "service.api", event
    assert event["message"] == 'quoted "message"', event
    assert counters == {"emitted": 1, "filtered": 2, "attempts": 1, "flushes": 1}, counters
    assert "too quiet" not in run.stdout and "not whole category" not in run.stdout
    print("PASS actual native JSONL record + independently parsed counters")

if __name__ == "__main__":
    main(sys.argv[1])
