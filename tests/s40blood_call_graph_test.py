#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Call resolution unit checks and optional offline replay of the LowIR project."""
import argparse
import copy
import json
from pathlib import Path
import shutil
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import s40blood_call_graph as cg

ARCHIVE = None


def row(name, calls=(), version="0", indirect=0):
    return dict(name=name, callees=list(calls), indirectCalls=indirect,
                definitionSha256=version * 64, interfaceSha256="a" * 64)


def unit(rows, imports=(), local=(), weak=()):
    """In-memory resolver inputs only. No ELF, recorded actions or receipts produced."""
    functions = {r["name"]: r for r in rows}
    symbols, names, sites = [], {}, {}
    for name in [*functions, *imports]:
        names[name] = [len(symbols)]
        bind = 0 if name in local else 2 if name in weak else 1
        defined = name in functions
        symbols.append(cg.Symbol(name, bind, 2, 0, int(defined), 0, 10 if defined else 0))
    for r in rows:
        for name in r["callees"]:
            if name in names:
                sites[names[r["name"]][0], names[name][0]] = (0, 4)
    return cg.Unit(functions, None, cg.ObjectFile(symbols, names, set(range(len(rows))), sites), {})


class Resolution(unittest.TestCase):
    def test_local_names_are_per_unit(self):
        def graph(version):
            return cg.Calls({k: unit([row("f", ["g"]), row("g", ["f"], v)], local=["f", "g"])
                             for k, v in (("A", version), ("B", "0"))})
        old, new = graph("0"), graph("1")
        delta = cg.differences(old, new)
        self.assertEqual(delta, {("A", "g"): ["definition"]})
        self.assertEqual([(p["unit"], p["function"], p["distance"]) for p in cg.paths(new, delta)],
                         [("A", "g", 0), ("A", "f", 1)])

    def test_crossings(self):
        provider = unit([row("g")])
        app = unit([row("f", ["g"], indirect=2)], imports=["g"])
        graph = cg.Calls({"a": app, "b": provider, "c": unit([row("g")], local=["g"])})
        self.assertEqual(graph.edges[("a", "f"), "g"][0], ("b", "g"))
        self.assertEqual(graph.status["indirect-call"], 2)

        no_site, wrong_kind, absent = copy.deepcopy(app), copy.deepcopy(app), copy.deepcopy(provider)
        no_site.elf.sites.clear()
        wrong_kind.elf.symbols[1] = wrong_kind.elf.symbols[1]._replace(kind=1)
        absent.functions.clear()
        absent.missing = "unavailable-lowering"
        weak = unit([row("g")], weak=["g"])
        for reason, importer, providers in (
            ("ambiguous-global", app, [provider, provider]),
            ("ambiguous-global", app, [weak, provider]),
            ("weak", app, [weak]),
            ("weak-import", unit([row("f", ["g"])], imports=["g"], weak=["g"]), [provider]),
            ("external-or-missing", app, [unit([row("g")], local=["g"])]),
            ("missing-symbol", unit([row("f", ["g"])]), [provider]),
            ("unsupported-import", wrong_kind, [provider]),
            ("unconfirmed-direct-site", no_site, [provider]),
            ("missing-lowering", app, [absent]),
        ):
            with self.subTest(reason=reason):
                graph = cg.Calls({"a": importer, **{str(i): u for i, u in enumerate(providers)}})
                self.assertEqual(graph.issues[("a", "f"), "g"], reason)
                self.assertFalse(graph.edges)

    def test_distinct_generations(self):
        def generation(caller, provider):
            return cg.Calls({caller: unit([row("main", ["run"])], imports=["run"]),
                             provider: unit([row("run")])})
        a, b = generation("a", "b"), generation("a", "c")
        delta = cg.differences(a, b)
        self.assertEqual(delta, {("a", "main"): ["resolution"], ("b", "run"): ["removed"],
                                 ("c", "run"): ["added"]})
        self.assertEqual({v["unit"] for v in cg.paths(a, delta)}, {"a", "b"})
        self.assertEqual({v["unit"] for v in cg.paths(b, delta)}, {"a", "c"})

    def test_exact_writer_budget(self):
        rows = [row(f"f{i:04}") for i in range(6144)]
        budget = 6 << 20
        size = len(cg.encoded(rows).encode()) - 2
        extra, tail = divmod(budget - size, len(rows))
        for i, item in enumerate(rows):
            item["name"] += "a" * (extra + (i < tail))
        facts = {"loweredDefinitions": dict(schema="cxc.native-lowered-definitions.v1",
                 scope="pre-optimization-lowir", complete=True, reason="observed",
                 reusable=False, functions=rows)}
        self.assertEqual(len(cg.encoded(rows).encode()) - 2, budget)
        self.assertEqual(len(cg.lowered(facts)[0]), len(rows))
        rows[-1]["name"] += "b"
        with self.assertRaisesRegex(ValueError, "lowered function budget"):
            cg.lowered(facts)

    def test_incomplete_and_invalid_blocks(self):
        base = dict(schema="cxc.native-lowered-definitions.v1", scope="pre-optimization-lowir",
                    complete=False, reason="observation-budget", reusable=False, functions=[])
        self.assertEqual(cg.lowered({})[1], "missing-lowered-definitions")
        self.assertEqual(cg.lowered({"loweredDefinitions": base})[1], "observation-budget")
        with self.assertRaises(ValueError):
            cg.lowered({"loweredDefinitions": dict(base, functions=[row("a")])})
        valid = dict(base, complete=True, reason="observed", functions=[row("a")])
        self.assertEqual(cg.lowered({"loweredDefinitions": valid})[0], {"a": row("a")})
        for mutation in ({"functions": [row("a"), row("a")]}, {"complete": 1}, {"reusable": True},
                         {"functions": [row("a", ["b", "b"])]}, {"functions": [row("a", indirect=False)]},
                         {"functions": [row("a", version="X")]}, {"functions": [row("\0")]}):
            with self.subTest(mutation=mutation), self.assertRaises(ValueError):
                cg.lowered({"loweredDefinitions": dict(valid, **mutation)})


class LowirReplay(unittest.TestCase):
    def setUp(self):
        if ARCHIVE is None:
            self.skipTest("pass --archive from s40blood_lowir_project_cli.py")

    def test_real_project(self):
        result = cg.explain(ARCHIVE, "cold", "body")
        self.assertFalse(result["skipTests"] or result["reusable"])
        change, = result["changes"]
        self.assertEqual(change["reasons"], ["definition"])
        self.assertIn("matches", change["function"])
        for side in ("old", "new"):
            graph = result[side]
            self.assertTrue(graph["conservative"] and graph["unresolvedDirectEdges"] > 0)
            base, query, app = graph["paths"]
            self.assertEqual([p["distance"] for p in (base, query, app)], [0, 1, 2])
            self.assertEqual(query["via"]["function"], base["function"])
            self.assertIn("phi_edge_query", query["function"])
            self.assertEqual(app["via"]["function"], query["function"])
            self.assertEqual(app["function"], "main")
            self.assertEqual(app["reason"], "cross-unit-direct-call")
            self.assertEqual(base["unit"], query["unit"])
            self.assertNotEqual(app["unit"], query["unit"])
        self.assertEqual(cg.explain(ARCHIVE, "body", "position")["changes"], [])
        self.assertEqual(cg.explain(ARCHIVE, "default", "clean")["changes"], [])

    def test_actual_site_and_elf_rejection(self):
        step = cg.Archive(ARCHIVE).load("cold")
        graph = cg.Calls(step.units)
        (key, name), (callee, (pos, _)) = next((k, v) for k, v in graph.edges.items()
                                                if k[0][0] != v[0][0])
        owner = step.units[key[0]]
        elf = owner.elf
        i, = elf.names[key[1]]
        j, = elf.names[name]
        record = step.actions[key[0]]["outputs"]["object"]
        leaf = Path(record["path"]).name
        data = bytearray((ARCHIVE/"project/.cx/native-dag"/owner.proof["generation"]/leaf).read_bytes())
        with self.assertRaises(ValueError):
            cg.read_object(data[:-1])
        data[4] = 1
        with self.assertRaises(ValueError):
            cg.read_object(data)
        data[4] = 2
        # Leave symbol and relocation entries intact, remove every E8 from the caller.
        sym = elf.symbols[i]
        start = int.from_bytes(data[40:48], "little") + sym.section*64
        lo = int.from_bytes(data[start+24:start+32], "little") + sym.offset
        self.assertEqual(data[lo+pos], 0xe8)
        data[lo:lo+sym.size] = bytes(sym.size)
        modified = cg.read_object(data)
        self.assertNotIn((i, j), modified.sites)
        self.assertNotEqual(key[0], callee[0])

    def test_mutated_archive(self):
        with tempfile.TemporaryDirectory() as tmp:
            base = Path(tmp).resolve()/"observed"
            shutil.copytree(ARCHIVE, base, symlinks=True)
            report = json.loads((base/"body/test.stdout").read_bytes())["build"]
            reused, compiled = report["units"]
            dag = base/"project/.cx/native-dag"

            def local(name):
                path = Path(name)
                return dag/path.parent.name/path.name

            for path in [base/"body/test.trace", base/"body/test.stdout", base/"abi.json",
                         next((base/"body/after").glob("*.json")), local(compiled["object"]),
                         local(reused["impactReport"]), local(compiled["impactReport"]),
                         local(compiled["dependencyReport"]), local(compiled["diagnosticReport"]),
                         local(next(iter(report["outputs"].values())))]:
                with self.subTest(leaf=path.name):
                    self.assertEqual(path.resolve(), path)
                    original = path.read_bytes()
                    try:
                        path.write_bytes(original + b"\n")
                        with self.assertRaises(ValueError):
                            cg.explain(base, "cold", "body")
                    finally:
                        path.write_bytes(original)
            with self.assertRaises(ValueError):
                cg.explain(base, "../cold", "body")


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--archive", type=Path)
    args, rest = cli.parse_known_args()
    ARCHIVE = args.archive
    unittest.main(argv=[sys.argv[0], *rest])
