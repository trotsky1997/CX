"""Observe genuine native delayed child records; no simulated producer."""
import subprocess
import pathlib
import json
import sys

def main(executable):
    run = subprocess.run([str(pathlib.Path(executable).resolve())], capture_output=True, text=True, timeout=30)
    print(run.stdout, end="")
    print(run.stderr, end="", file=sys.stderr)
    assert run.returncode == 0, run.returncode
    events = [json.loads(line) for line in run.stdout.splitlines()]
    assert len(events) == 3, events
    one,two,counters = events
    assert [(e["sequence"],e["category"],e["message"]) for e in (one,two)] == [(11,"before","first"),(12,"after","second")]
    assert [e["source"] for e in (one,two)] == [
        {"file":"first.cpp","function":"source1","line":3,"column":4},
        {"file":"second.cpp","function":"source2","line":5,"column":6},
    ]
    assert [e["fields"] for e in (one,two)] == [
        [{"name":"owned","type":"string","value":"one"}],
        [{"name":"owned","type":"string","value":"two"}],
    ]
    assert "mutated" not in run.stdout
    assert counters=={"admission":[1,2],"accepted":2,"delivered":2,"failed":0,"dropped":0}
    print("PASS actual AsyncSink owning delayed events, independent JSONL observation")

if __name__ == "__main__":
    main(sys.argv[1])
