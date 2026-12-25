"""Source-ready contract probe for the 30A FilteredSink JSONL fixture.

This intentionally does not execute or emulate the native logger.  It checks
the concrete native fixture text and reports the positive and negative
controls that the pending native run must observe.
"""
from pathlib import Path
import argparse
import json


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument(
        "--source",
        type=Path,
        default=Path(__file__).with_name("cx_logging_context_filter_module.cpp"),
        help="native fixture source (default: tests/cx_logging_context_filter_module.cpp)",
    )
    parser.add_argument("--trace-output", type=Path,
                        help="actual native recovery stdout, not simulated")
    args = parser.parse_args()
    source = args.source.read_text(encoding="utf-8")

    positive = [
        'TextView::check("service[.]api")',
        'ContextLogger match(borrowed,"service.api")',
        'Level::warn,"accepted"',
        'format_event(sink->records[0],Format::json_lines)',
    ]
    negative = [
        'ContextLogger mismatch(borrowed,"prefix.service.api")',
        'Level::info,"too quiet"',
        'counts.emitted==1 && counts.filtered==2 && sink->attempts==2',
    ]
    missing = [needle for needle in positive + negative if needle not in source]
    if missing:
        raise AssertionError("fixture contract text missing: " + ", ".join(missing))

    print("positive: service.api/warn is formatted as JSONL")
    print("negative: prefix.service.api and service.api/info are filtered")
    print("observable: emitted=1, filtered=2, attempts=2")
    if args.trace_output is None:
        print("source-only probe; no native binary invoked")
        return
    event, counts = [json.loads(line) for line in
                     args.trace_output.read_text(encoding="utf-8").splitlines()]
    assert event["category"] == "service.api"
    assert event["message"] == "recovered-child" and event["sequence"] == 3
    assert [(f["name"], f["type"], f["value"]) for f in event["fields"]] == [
        ("operation", "string", "recover"), ("count", "uint64", 42)]
    assert counts == {"kind": "filter_recovery_trace", "emitted": 1, "filtered": 1,
                      "attempts": 2, "sibling_records": 3, "write_failures": 1,
                      "flush_failures": 1, "retry_delivered": 2,
                      "child_flushes": 2, "sibling_flushes": 2}
    print("actual native recovery stdout: 2 JSONL records verified")


if __name__ == "__main__":
    main()
