#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Check a cold S40header ordinary include census offline and write inspectable H1 tables."""

import argparse
import json
import re
import sys
from pathlib import Path
from tempfile import TemporaryDirectory

if __package__:
    from . import s40header_trace_inputs as inputs
    from .s40header_trace_events import Walker
    from .s40header_trace_stats import Graph, Tables
else:
    import s40header_trace_inputs as inputs
    from s40header_trace_events import Walker
    from s40header_trace_stats import Graph, Tables

require = inputs.require


def selection(census, partial):
    all_names = {f"{g}-{i:04d}" for g, count in inputs.COUNTS.items() for i in range(count)}
    require(census.is_dir() and not census.is_symlink(), "invalid census directory")
    present = set()
    for d in census.iterdir():
        require(d.is_dir() and not d.is_symlink() and d.name in all_names, "invalid action " + d.name)
        present.add(d.name)
    missing = sorted(all_names - present)
    require(present and (partial or not missing), f"incomplete census, missing {len(missing)} actions")
    return present, missing


def action(baseline, graph, d, i, driver):
    g = graph.name
    run = inputs.h.read(d / "run.json")
    r = json.loads(run, object_pairs_hook=inputs.h.fields)
    sdk, out, target = inputs.bind_call(r, baseline.expected[g][i], g, i, driver, baseline.module_args)
    trace, deps, stderr, peak = inputs.load_action(d, r, target)
    graph.start(i, baseline.bind(g, i, out, d, sdk, deps))
    w = Walker(deps, graph)
    counts = w.run(trace, deps)
    require(w.roots == baseline.module_order(r["source"]), "cursor roots disagree with ordered module providers")
    graph.finish(r, counts, inputs.h.digest(run), stderr, peak)
    return sdk, str(out.parent)


def report(args, out):
    present, missing = selection(args.census, args.partial)
    require(re.fullmatch(r"[0-9a-f]{64}", args.driver_sha256), "invalid driver SHA-256")
    b = inputs.Baseline(args)
    graphs = {}
    locations = set()
    with Tables(out) as tables:
        for g, count in inputs.COUNTS.items():
            graph = Graph(g, b, tables)
            for i in range(count):
                name = f"{g}-{i:04d}"
                if name not in present:
                    b.skip(g, i)
                    continue
                try:
                    locations.add(action(b, graph, args.census / name, i, args.driver_sha256))
                except (KeyError, ValueError, TypeError, StopIteration, IndexError, OverflowError) as error:
                    raise ValueError(f"{name}: {error}") from error
                require(len(locations) == 1, "mixed staging directories")
                if i % 100 == 99:
                    print(f"{g} {i + 1}/{count}", file=sys.stderr, flush=True)
            if graph.actions:
                graphs[g] = graph.summarize()
        b.close(args.partial)
    sdk, census = locations.pop()
    result = {
        "schema": "cx.s40header-include-census.v1",
        "accepted": True,
        "complete": not args.partial,
        "scope": "partial" if args.partial else "full",
        "reusable": False,
        "driverSha256": args.driver_sha256,
        "originalSha256": inputs.ORIGINAL,
        "inventorySha256": inputs.transition.BLOOD,
        "moduleOrderSha256": inputs.MODULES if args.modules else None,
        "modules": b.modules,
        "missing": missing,
        "missingProviders": sorted(b.missing_providers),
        "actions": len(present),
        "events": sum(g["totals"]["events"] for g in graphs.values()),
        "graphs": graphs,
        "sdk": sdk,
        "capture": census,
        "tables": tables.manifest(),
    }
    (out / "summary.json").write_text(
        json.dumps(result, ensure_ascii=False, sort_keys=True, indent=2) + "\n", encoding="utf-8"
    )
    return result


def main():
    p = argparse.ArgumentParser(description=__doc__)
    for name in ("census", "original", "inventory", "modules", "output"):
        p.add_argument("--" + name, type=Path, required=name != "modules")
    p.add_argument("--driver-sha256", required=True)
    p.add_argument("--partial", action="store_true", help="accept an explicit subset, never report complete")
    args = p.parse_args()
    try:
        out = args.output
        require(not out.exists() and not out.is_symlink(), "output must be new")
        require(
            not any(out.resolve().is_relative_to(p.resolve()) for p in (args.census, args.inventory)),
            "would write into input",
        )
        out.parent.mkdir(exist_ok=True, parents=True)
        with TemporaryDirectory(dir=out.parent, prefix=".trace-") as tmp:
            summary = report(args, Path(tmp))
            Path(tmp).rename(out)
        print(json.dumps({k: summary[k] for k in ("scope", "complete", "reusable", "actions", "events")}))
    except (OSError, ValueError, TypeError, KeyError, IndexError, EOFError, StopIteration) as e:
        p.error(str(e))


if __name__ == "__main__":
    main()
