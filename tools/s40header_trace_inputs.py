# SPDX-License-Identifier: Apache-2.0
"""Bind the measured actions to the frozen S40blood inventory and ordered module providers."""

import csv
import gzip
import hashlib
import json
import math
import re
from pathlib import PurePosixPath as Path

if __package__:
    from . import s40header_budget as budget
    from . import s40header_entry as entry
    from . import s40header_transition as transition
else:
    import s40header_budget as budget
    import s40header_entry as entry
    import s40header_transition as transition

h = entry.h
require = h.require
ORIGINAL = "b2ccb6372f23b219237d4a01f7c648a813ea455291374b7c4cbc2f4bc9bbcc9d"
MODULES = "673bc72c50cb9453aa7b57ec16e772c9e16b684feee7dec5d3c5bc98c71c0d25"
GRAPHS = {"n2": "CXC-N2", "x1": "CX-X1"}
COUNTS = {"n2": 722, "x1": 958}


def inflate(path, expected, size=None):
    require(path.is_file() and not path.is_symlink(), f"missing compressed evidence {path}")
    limit = 32 * 1024 * 1024
    with gzip.open(path, "rb") as f:
        data = f.read(limit + 1)
    require(
        len(data) <= limit and (size is None or len(data) == size) and h.digest(data) == expected,
        f"size or hash {path}",
    )
    return json.loads(data, object_pairs_hook=h.fields)


def stamp(file):
    digest = hashlib.sha256()
    with file.open("rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def sequence(base, name):
    with (base / (name + ".csv")).open(newline="", encoding="utf-8") as f:
        rows = csv.reader(f)
        next(rows)
        yield from rows


def bind_call(r, ref, graph, i, driver, extra):
    require(
        h.number(r["ordinal"])
        and (r["graph"], r["ordinal"], r["id"], r["cwd"], r["source"], r["sourceSha256"], r["driver"])
        == (graph, i, ref["id"], ref["cwd"], ref["source"], ref["sha"], driver),
        "wrong action or driver",
    )
    args = r["argv"]
    require(type(args) is list and args and all(type(a) is str for a in args), "invalid argument vector")
    binary = Path(args[0])
    sdk = str(binary.parent.parent / "sysroot")
    out = Path(args[args.index("-o") + 1]).parent
    target = str(out / ("unit.obj" if graph == "n2" else "unit.o"))
    require(
        binary.is_absolute()
        and binary.parts[-2:] == ("bin", "cxc")
        and out.is_absolute()
        and out.name == f"{graph}-{i:04d}"
        and ".." not in binary.parts + out.parts,
        "unexpected action directory",
    )
    flags = ref["argv"][: ref["argv"].index("-c")]
    if graph == "n2":
        flags = [s for s in flags[1:] if not s.startswith(("--dependency-facts=", "--diagnostic-facts="))]
    flags = ["--sysroot=" + sdk if s.startswith("--sysroot=") else s for s in flags]
    expected = [
        str(binary),
        *flags,
        "--stats",
        f"--native-include-trace={out}/trace.json",
        f"--diagnostic-facts={out}/diag.json",
        f"--dependency-facts={out}/deps.json",
        "-c",
        ref["source"],
        "-o",
        target,
        *extra(ref["source"], out),
    ]
    require(args == expected, "driver arguments or module order changed")
    require(
        all(r[k] is True for k in ("accepted", "complete", "identicalObject", "identicalDiagnostics"))
        and r["reason"] == "observed"
        and r["returncode"] == 0
        and r["objectSha256"] == ref["obj"]
        and r["diagnosticSha256"] == ref["diag"],
        "changed object, diagnostic or action",
    )
    require(
        all(
            h.number(r[k])
            for k in ("events", "units", "inputs", "probes", "returncode", "rssKiB", "traceBytes", "elapsedNs")
        )
        and r["elapsedNs"] > 0
        and r["rssKiB"] > 0
        and all(type(r[k]) in (int, float) and math.isfinite(r[k]) and r[k] >= 0 for k in ("userSec", "systemSec")),
        "invalid action counters",
    )
    return sdk, out, target


def load_action(path, r, target):
    trace = inflate(path / "trace.json.gz", r["traceSha256"], r["traceBytes"])
    deps = inflate(path / "deps.json.gz", r["dependenciesSha256"])
    diag = entry.document(path / "diag.json", r["diagnosticSha256"])
    require(
        trace.keys()
        == {
            "schema",
            "scope",
            "reusable",
            "accepted",
            "complete",
            "truncated",
            "reason",
            "source",
            "object",
            "cxxEdition",
            "unitCount",
            "eventCount",
            "events",
        }
        and trace["schema"] == "cxc.native-include-trace.v1"
        and trace["scope"] == "ordinary-preprocessor"
        and trace["reusable"] is trace["truncated"] is False
        and trace["reason"] == "observed"
        and trace["unitCount"] == r["units"]
        and trace["eventCount"] == r["events"]
        and deps["schema"] == "cxc.native-tu-dependencies.v1"
        and deps["target"] == "linux-x64"
        and deps["safety"] == "ordinary-native"
        and deps["cacheable"] is True
        and deps["probeAttempts"] == r["probes"]
        and len(deps["inputs"]) == r["inputs"]
        and h.number(deps["objectBytes"])
        and deps["objectBytes"] > 0
        and diag["schema"] == "cxc.native-diagnostic-facts.v1"
        and diag["target"] == "linux-x64"
        and all(x["accepted"] is x["complete"] is True and x["source"] == r["source"] for x in (trace, deps, diag))
        and deps["object"] == trace["object"] == target
        and deps["cxxEdition"] == trace["cxxEdition"] == 29,
        "unbound trace, diagnostics or dependencies",
    )
    h.validate(deps, r["sourceSha256"])
    stderr = h.read(path / "stderr")
    peaks = re.findall(
        rb"(?m)^cppgm compile stats " + re.escape(r["source"].encode()) + rb": .*? peak_rss_kb=(\d+)", stderr
    )
    require(len(peaks) == 1 and 0 < int(peaks[0]) <= r["rssKiB"], "unbound peak RSS")
    if (path / "stdout").exists():
        require(h.read(path / "stdout") == b"", "unexpected standard output")
    obj = path / Path(target).name
    if obj.exists():
        h.read(obj, r["objectSha256"], deps["objectBytes"])
    return trace, deps, h.digest(stderr), int(peaks[0])


class Baseline:
    def __init__(self, args):
        self.expected = entry.document(args.original, ORIGINAL)
        self.report = entry.document(args.inventory / "summary.json", transition.BLOOD)["entry"]
        self.base = args.inventory / "entry"
        budget.verify_tables(self.base, self.report, entry.EntryTables.columns)
        self.mods = entry.document(args.modules, MODULES) if args.modules else {}
        self.module_by_name, self.provider, self.rows = {}, {}, {}
        for row in entry.rows(self.base, "tu"):
            graph = {"CXC-N2": "n2", "CX-X1": "x1"}[row["graph"]]
            i = int(row["tu"])
            ref = self.expected[graph][i]
            require(
                (
                    row["action"],
                    row["source"],
                    row["sourceSha256"],
                    row["cwd"],
                    json.loads(row["recordedArguments"]),
                    row["objectSha256"],
                    row["diagnosticSha256"],
                    row["dependencyFacts"],
                )
                == (
                    ref["id"],
                    ref["source"],
                    ref["sha"],
                    ref["cwd"],
                    ref["argv"],
                    ref["obj"],
                    ref["diag"],
                    ref["dep"],
                ),
                "original action differs from published inventory",
            )
            self.rows[graph, i] = row
            if row["source"] in self.mods:
                name = self.mods[row["source"]]["name"]
                self.module_by_name[name] = row["source"]
                self.provider[name] = i
        require(
            {k: len(v) for k, v in self.expected.items()} == COUNTS
            and len(self.rows) == sum(COUNTS.values())
            and len(self.mods) == len(self.provider),
            "incomplete original inventory",
        )
        self.aliases = {(r["graph"], r["alias"]): r for r in entry.rows(self.base, "aliases")}
        self.files = {(r["graph"], r["physical"]): r for r in entry.rows(self.base, "physical")}
        self.candidates = {
            (r["graph"], r["candidate"]): (r["path"], r["opened"] == "1")
            for r in entry.rows(self.base, "lookup-paths")
        }
        self.by_id, self.by_physical = {}, {}
        self.inputs = sequence(self.base, "inputs")
        self.lookups = sequence(self.base, "lookups")
        self.missing_providers = set()
        self.modules = {}

    def module_args(self, source, out):
        if not source.endswith(".cppm"):
            return []
        require(source in self.mods, "missing module inventory")
        spec = self.mods[source]
        return [
            "--module-ordinary",
            "--module-provider=" + spec["name"],
            "--module-bmi=" + str(out / "unit.bmi"),
            "--module-facts=" + str(out / "module.json"),
            *(f"--module-import={n}={out.parent}/x1-{self.provider[n]:04d}/unit.bmi" for n in spec["imports"]),
        ]

    def module_order(self, source):
        roots, seen = [source], set()

        def visit(name):
            if name not in seen:
                seen.add(name)
                child = self.module_by_name[name]
                for dep in self.mods[child]["imports"]:
                    visit(dep)
                roots.append(child)

        for n in self.mods.get(source, {}).get("imports", []):
            visit(n)
        return roots

    def product(self, out, d, source, deps):
        files = {}
        if not source.endswith(".cppm"):
            return files
        spec = self.mods[source]
        m = json.loads(h.read(d / "module.json"), object_pairs_hook=h.fields)
        data = h.read(d / "unit.bmi")
        require(
            m["schema"] == "cxc.native-ordinary-module.v1"
            and m["kind"] == "provider"
            and m["source"] == source
            and m["accepted"] is m["validatedBmi"] is True
            and m["object"] == deps["object"]
            and m["objectBytes"] == deps["objectBytes"]
            and m["bmi"] == str(out / "unit.bmi")
            and m["bmiBytes"] == len(data)
            and data.startswith(b"CXOBMI01")
            and m["target"] == "linux-x64"
            and m["cxxEdition"] == 29
            and m["module"] == spec["name"]
            and [x["name"] for x in m["imports"]] == spec["imports"],
            "unbound module metadata",
        )
        for item in m["imports"]:
            ordinal = self.provider[item["name"]]
            path = str(out.parent / f"x1-{ordinal:04d}/unit.bmi")
            require(path == item["bmi"], "wrong provider")
            old = str(Path(self.rows["x1", ordinal]["object"]).with_suffix(".bmi"))
            files[old] = (path, item["bmiBytes"])
        self.modules[source] = {
            "module": spec["name"],
            "bmiSha256": h.digest(data),
            "factsSha256": stamp(d / "module.json"),
            "imports": spec["imports"],
        }
        return files

    def bind(self, graph, ordinal, out, d, sdk, deps):
        row = self.rows[graph, ordinal]
        g = GRAPHS[graph]
        root = self.report["graphs"][g]["sysroot"] + "/"

        def remap(path):
            return sdk + "/" + path[len(root) :] if path.startswith(root) else path

        imports = self.product(out, d, row["source"], deps)
        require(
            int(row["inputs"]) == len(deps["inputs"])
            and int(row["identities"]) == deps["inputIdentities"]
            and int(row["lookupPaths"]) == len(deps["includeProbes"])
            and int(row["probeAttempts"]) == deps["probeAttempts"],
            "dependency counts differ",
        )
        nodes = {}
        bmi = []
        for n, item in enumerate(deps["inputs"]):
            key, i, index, alias, physical, role = next(self.inputs)
            require((key, int(i), int(index)) == (g, ordinal, n), "different dependency order")
            require((role == "resource") == (n in deps.get("resourceInputs", [])), "wrong resource role")
            src = self.files[g, physical]
            name = self.aliases[g, alias]["spelling"]
            if role == "bmi":
                path, size = imports.pop(name.replace("/.pending-", "/"))
                require((item["path"], item["bytes"]) == (path, size), "BMI mismatch")
                provider = Path(path).parent.name
                saved = d.parent / provider / "unit.bmi"
                if saved.is_file():
                    h.read(saved, item["sha256"], size)
                else:
                    self.missing_providers.add(provider)
                bmi.append({"provider": provider, "sha256": item["sha256"], "oldSha256": src["sha256"]})
            else:
                require(
                    (item["path"], item["sha256"], item["bytes"])
                    == (remap(name), src["sha256"], int(src["bytes"])),
                    f"changed input path/order/bytes: {name} vs {item['path']}",
                )
            identity = g, item["device"], item["inode"]
            require(
                self.by_id.setdefault(identity, physical) == physical
                and self.by_physical.setdefault((g, physical), identity) == identity,
                "split or merged aliases",
            )
            nodes[item["path"]] = int(physical)
        require(not imports, "missing BMI")
        if bmi:
            self.modules[row["source"]]["inputs"] = bmi
        for n, r in enumerate(deps["includeProbes"]):
            key, i, index, ref = next(self.lookups)
            path, opened = self.candidates[g, ref]
            require(
                (key, int(i), int(index)) == (g, ordinal, n) and (r["path"], r["opened"]) == (remap(path), opened),
                f"different lookup order/state: {n}, {path} vs {r['path']}",
            )
        return nodes

    def skip(self, g, i):
        for _ in range(int(self.rows[g, i]["inputs"])):
            next(self.inputs)
        for _ in range(int(self.rows[g, i]["lookupPaths"])):
            next(self.lookups)

    def close(self, partial):
        if not partial:
            require(
                not self.missing_providers
                and len(self.modules) == 20
                and next(self.inputs, None) is None
                and next(self.lookups, None) is None,
                "incomplete observation",
            )
        self.inputs.close()
        self.lookups.close()
