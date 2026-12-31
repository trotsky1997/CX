#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""H2 physical barriers, scheduling and published observations."""
import copy
import json
import os
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import s40header_analysis as cli
import s40header_analysis_facts as f


class Physical(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name).resolve()/"project"
        self.root.mkdir()
        self.source = self.root/"a.cpp"
        self.source.write_bytes(b'#include "answer.hpp"\nint f() {return answer;}\n')
        self.later = self.root/"later"
        self.later.mkdir()
        self.header = self.later/"answer.hpp"
        self.header.write_bytes(b"const int answer=42;\n")
        self.missing = self.root/"early"/"answer.hpp"
        rows = [f.file_record(p, 1024)[0] for p in (self.source, self.header)]
        self.dep = dict(schema="cxc.native-analysis-inputs.v1", complete=True, cacheable=False,
                        target="linux-x64", cxxEdition=29, source=str(self.source), volatileTime=False,
                        resourceEmbed=False, inputBytes=sum(r["bytes"] for r in rows), inputIdentities=2,
                        probeAttempts=2, inputs=rows, includeProbes=[
                            dict(path=str(self.missing), opened=False), dict(path=str(self.header), opened=True)])

    def live(self):
        return f.Live([self.root])

    def test_shadow_and_recovery(self):
        live = self.live()
        live.verify(self.dep)
        self.assertEqual(live.barrier(), dict(files=2, absent=1))
        self.missing.parent.mkdir()
        self.missing.write_bytes(self.header.read_bytes())
        self.assertEqual(self.live().changes(self.dep), ["new-shadow"])
        with self.assertRaises(ValueError):
            live.barrier()
        self.missing.unlink()
        self.live().verify(self.dep)

    def test_content_identity_and_volatile(self):
        before = self.header.stat()
        live = self.live()
        live.verify(self.dep)
        self.header.write_bytes(b"const int answer=41;\n")
        os.utime(self.header, ns=(before.st_atime_ns, before.st_mtime_ns))
        self.assertEqual(self.live().changes(self.dep), ["dependency-content"])
        with self.assertRaises(ValueError):
            live.barrier()
        self.header.rename(self.root/"old")
        self.assertEqual(self.live().changes(self.dep), ["dependency-removed"])
        self.header.write_bytes(b"const int answer=42;\n")
        self.dep["volatileTime"] = True
        self.source.write_bytes(b"int x;\n")
        self.assertEqual(self.live().changes(self.dep), ["dependency-replaced", "source-content", "volatile-time"])

    def test_aliases(self):
        link = self.root/"alias"
        os.link(self.header, link)
        row = self.live().get(str(link))
        self.assertEqual(row["inode"], self.dep["inputs"][1]["inode"])
        self.assertNotEqual(row["path"], self.dep["inputs"][1]["path"])
        self.assertEqual(self.live().get(str(self.later/".."/"a.cpp"))["sha256"], self.dep["inputs"][0]["sha256"])
        link.unlink()
        link.symlink_to(self.later)
        for name in (link/"missing.hpp", link/".."/"a.cpp", self.root/".."/"project"/"a.cpp",
                     self.root.parent/"other", self.root):
            with self.assertRaises(ValueError):
                self.live().get(str(name))
        with self.assertRaises(ValueError):
            f.Live([link])

    def test_dependency_shape(self):
        summary = f.dependencies(self.dep, str(self.source))
        self.assertEqual(summary["files"], 2)
        for key, value in (("schema", "cxc.native-tu-dependencies.v1"), ("object", "/obj"),
                           ("cacheable", True), ("complete", False), ("inputBytes", 0), ("inputIdentities", 3),
                           ("probeAttempts", 1), ("source", str(self.header)), ("resourceEmbed", True)):
            with self.assertRaises(ValueError, msg=key):
                f.dependencies(dict(self.dep, **{key: value}), str(self.source))
        for i in range(2):
            dep = copy.deepcopy(self.dep)
            dep["includeProbes"][i]["opened"] = not dep["includeProbes"][i]["opened"]
            with self.assertRaises(ValueError):
                f.dependencies(dep, str(self.source))
        with self.assertRaises(ValueError):
            f.decode(b'{"inputs":[],"inputs":[]}')

    def test_input_tamper(self):
        before = f.inputs.digest(self.source.read_bytes())
        self.assertTrue(f.blob(self.source, expected=before))
        self.source.write_bytes(b"int f();\n")
        with self.assertRaises(ValueError):
            f.blob(self.source, expected=before)

    def test_one_action_cannot_see_another_workspace(self):
        foreign = self.root.parent/"different"
        foreign.mkdir()
        dep = copy.deepcopy(self.dep)
        dep["includeProbes"][0]["path"] = str(foreign/"other.hpp")
        live = f.Live([self.root, foreign], {str(self.source): (str(self.root)+"/",)})
        live.verify(self.dep)
        with self.assertRaises(ValueError):
            live.verify(dep)


class Ordering(unittest.TestCase):
    def test_same_context_changed_first(self):
        def action(cwd, opt):
            return dict(cwd=cwd, argv=["-D"+opt, "--sysroot=/old", "-c", "/src/q.cpp"])
        rows = dict(a=action("/one", "A"), b=action("/one", "A"), c=action("/one", "A"),
                    d=action("/one", "B"), e=action("/two", "B"))
        compiler = Path("/new/bin/cxc")
        causes = {k: [] for k in rows}
        causes["c"] = ["source-content"]
        self.assertEqual(cli.plan(rows, compiler, [], 2, causes), [["c"], ["a", "b"], ["d"], ["e"]])
        self.assertEqual(cli.prefix("a", rows["a"], compiler, ["LIMIT=9"]),
                         [str(compiler), "-DA", "--sysroot=/new/sysroot", "-DLIMIT=9"])
        with self.assertRaises(ValueError):
            cli.plan(rows, compiler, ["-o"], 1, causes)
        with self.assertRaises(ValueError):
            cli.plan(rows, compiler, [], 257, causes)

    def test_partial_and_zero_share(self):
        receipt = dict(schema="cxc.native-header-batch.v1", analysis=True, reusable=False,
                       actions=3, continuations=2, independent=1, checkpoints=1, prefixDeclarations=27)
        for field, value in (("analysis", False), ("actions", 2), ("independent", 0), ("reusable", True),
                             ("checkpoints", False), ("checkpoints", 2), ("prefixDeclarations", 0)):
            with self.assertRaises(ValueError, msg=field):
                cli.header_receipt(f.encode(dict(receipt, **{field: value})), 3, True)
        zero = dict(receipt, checkpoints=0, independent=3, continuations=0, prefixDeclarations=0)
        for doc in (receipt, zero):
            parsed = cli.header_receipt(f.encode(doc), 3, True)
            work = cli.totals([dict(batch=parsed)], {"a": {}}, "analysis")
            self.assertEqual(work["freshAnalyses"], 4)
            self.assertEqual(work["priorResultsSubstituted"], 0)

    def test_difference_classes(self):
        old = dict(semanticSha256="a", definitionsComplete=True, interfaceSha256="b",
                   implementationSha256="c")
        self.assertEqual(f.difference(None, old), ["no-comparison"])
        self.assertEqual(f.difference(old, old), ["unchanged-observations"])
        for field in ("interface", "implementation"):
            changed = dict(old, **{field+"Sha256": "d"})
            self.assertEqual(f.difference(old, changed), [field])
            changed["definitionsComplete"] = False
            self.assertEqual(f.difference(old, changed), ["definition-scope-unknown"])
        with self.assertRaises(ValueError):
            cli.compare(dict(observed=old, raw=dict(analysis="a")),
                        dict(observed=old, raw=dict(analysis="b")))


@unittest.skipUnless(os.getenv("S40HEADER_ACTIONS"), "use the frozen 13 inventory")
class Production(unittest.TestCase):
    def setUp(self):
        self.inventory = Path(os.environ["S40HEADER_ACTIONS"]).resolve()

    @unittest.skipUnless(os.getenv("S40HEADER_BATCH"), "use the Linux macro edit run")
    def test_macro_changes_schedule_all_requested_actions(self):
        root = Path(os.environ["S40HEADER_BATCH"]).resolve()
        before = json.loads((root/"cxanalysis-1.log").read_bytes())
        after = json.loads((root/"cxanalysis-3.log").read_bytes())
        first = f.decode(f.blob(root/"cxanalysis-1/receipt.json", expected=before["receiptSha256"]))
        folder = root/"cxanalysis-3"
        latest = f.decode(f.blob(folder/"receipt.json", expected=after["receiptSha256"]))
        self.assertEqual(latest["previousSha256"], before["receiptSha256"])
        self.assertEqual(latest["selection"], first["selection"])
        self.assertEqual(latest["tool"], first["tool"])
        self.assertFalse(latest["solo"])
        self.assertEqual(latest["work"]["freshAnalyses"], 5)
        self.assertEqual(latest["work"]["priorResultsSubstituted"], 0)
        self.assertEqual(latest["settings"]["defines"], ["CX_HEADER_SCHEDULING_TEST=1"])
        prior = {k: v["observed"] for batch in first["batches"] for k, v in batch["outputs"].items()}
        rows = cli.selection(self.inventory, latest["selection"])
        covered = []
        for i, batch in enumerate(latest["batches"]):
            self.assertIn("-DCX_HEADER_SCHEDULING_TEST=1", batch["argv"])
            for j, key in enumerate(batch["keys"]):
                _, raw, obs = cli.result(folder/f"batch-{i}", j, rows[key]["source"], True)
                self.assertEqual(batch["outputs"][key], dict(raw=raw, observed=obs))
                self.assertEqual(latest["reasons"][key], ["arguments"])
                self.assertEqual(f.difference(prior[key], obs), latest["differences"][key])
                self.assertEqual(latest["differences"][key], ["definition-scope-unknown"])
                covered.append(key)
        self.assertCountEqual(covered, first["selection"])

    def test_frozen_selection(self):
        compiler = Path("/sdk/bin/cxc")
        for graph, count in (("n2", 722), ("x1", 938)):
            actions = cli.selection(self.inventory, None, graph)
            groups = cli.plan(actions, compiler, [], 64, {k: [] for k in actions})
            self.assertEqual(len(actions), count)
            self.assertCountEqual([k for group in groups for k in group], list(actions))
            for group in groups:
                self.assertLessEqual(len(group), 64)
                self.assertEqual(len({tuple(cli.prefix(k, actions[k], compiler, [])) for k in group}), 1)
        with self.assertRaises(ValueError):
            cli.selection(self.inventory, ["x1-0000", "x1-0000"])
        raw = json.loads(self.inventory.read_bytes())
        index = next(i for i, a in enumerate(raw["x1"]) if a["source"].endswith(".cppm"))
        with self.assertRaises(ValueError):
            cli.selection(self.inventory, [f"x1-{index:04d}"])
        with tempfile.TemporaryDirectory() as tmp:
            changed = Path(tmp).resolve()/"actions.json"
            raw["x1"][-1]["argv"].append("-DOTHER")
            changed.write_bytes(f.encode(raw))
            with self.assertRaises(ValueError):
                cli.selection(changed, ["x1-0000"])

    @unittest.skipUnless(os.getenv("S40HEADER_PHASES"), "use the H2 standalone controls")
    def test_independent_analysis_archive(self):
        archive = Path(os.environ["S40HEADER_PHASES"]).resolve()
        files = sorted(archive.glob("*-analysis-0/analysis.json"))
        self.assertTrue(files)
        actions = cli.selection(self.inventory, [file.parent.name.split("-analysis")[0] for file in files])
        for file in files:
            key = file.parent.name.split("-analysis")[0]
            row = actions[key]
            raw = file.read_bytes()
            for profile in (0, 1):
                folder = archive/f"{key}-analysis-{profile}"
                run = json.loads((folder/"run.json").read_bytes())
                self.assertEqual(run["id"], row["id"])
                self.assertEqual(run["signature"], f.inputs.digest(raw))
                self.assertEqual((folder/"analysis.json").read_bytes(), raw)
            dep, observed = f.analysis(f.decode(raw), row["source"])
            self.assertEqual(observed["sourceSha256"], row["sha"])
            compiled = archive/f"{key}-compile-0"
            unit = json.loads((compiled/"deps.json").read_bytes())
            for field in ("inputs", "includeProbes", "source", "cxxEdition", "inputBytes",
                          "inputIdentities", "probeAttempts", "resourceEmbed", "volatileTime"):
                self.assertEqual(dep[field], unit[field], (key, field))
            self.assertEqual(observed["diagnosticsSha256"],
                             f.fingerprint(json.loads((compiled/"diag.json").read_bytes())))
        for field in ("dependencies", "semantic", "diagnostics"):
            doc = f.decode(raw)
            doc[field]["source"] += ".old"
            with self.assertRaises(ValueError):
                f.analysis(doc, row["source"])
        doc = f.decode(raw)
        doc["reusable"] = True
        with self.assertRaises(ValueError):
            f.analysis(doc, row["source"])

    @unittest.skipUnless(os.getenv("S40HEADER_BATCH"), "use the Linux batch and audit reports")
    def test_archived_batches(self):
        """Check a transported copy. No claim of live filesystem identity on this host."""
        root = Path(os.environ["S40HEADER_BATCH"]).resolve()
        expected = {}
        for i, mode in enumerate(("analysis", "compile"), 1):
            base = root/f"cxanalysis-{i}"
            label = json.loads(base.with_suffix(".log").read_bytes())
            audit = json.loads((root/f"cxanalysis-audit{i}.log").read_bytes())
            self.assertEqual(audit["previousSha256"], label["receiptSha256"])
            self.assertEqual((audit["freshActions"], audit["status"]), (0, "verified-archive"))
            report = f.decode(f.blob(base/"receipt.json", expected=label["receiptSha256"]))
            self.assertIs(report["reusable"], False)
            self.assertEqual(report["settings"]["mode"], mode)
            rows = cli.selection(self.inventory, report["selection"])
            compiler = Path(report["tool"]["driver"]["path"])
            groups = report["batches"]
            self.assertEqual(cli.totals(groups, report["solo"], mode), report["work"])
            self.assertEqual(report["work"]["priorResultsSubstituted"], 0)
            self.assertGreater(report["work"]["continuations"], 0)
            self.assertCountEqual([key for group in groups for key in group["keys"]], list(rows))
            summary = {}
            for seq, group in enumerate(groups):
                folder = base/f"batch-{seq}"
                original = Path(report["directory"])/folder.name
                keys = group["keys"]
                args = cli.command(original, keys, rows, compiler, report["settings"], False)
                self.assertEqual(group["argv"], args)
                batch = f.blob(folder/"batch.json", expected=group["batchSha256"])
                self.assertEqual(cli.header_receipt(batch, len(keys), i == 1), group["batch"])
                for j, key in enumerate(keys):
                    output = group["outputs"][key]
                    summary[key] = output
                    if i == 1:
                        deps, raw, observed = cli.result(folder, j, rows[key]["source"], True)
                        self.assertEqual(raw, output["raw"])
                        self.assertEqual(observed, output["observed"])
                        expected[key] = (deps, f.decode(f.blob(folder/f"{j}.analysis.json"))["diagnostics"])
                    else:
                        raw = output["raw"]
                        obj = f.blob(folder/f"{j}.o", expected=raw["object"])
                        diag = f.decode(f.blob(folder/f"{j}.diagnostics.json", expected=raw["diagnostics"]))
                        deps = f.decode(f.blob(folder/f"{j}.deps.json", expected=raw["dependencies"]))
                        f.dependencies(deps, rows[key]["source"], object_file=original/f"{j}.o", size=len(obj))
                        self.assertEqual((raw["object"], raw["diagnostics"]), (rows[key]["obj"], rows[key]["diag"]))
                        self.assertEqual(diag, expected[key][1])
                        for field in ("inputs", "includeProbes", "source", "probeAttempts", "inputBytes"):
                            self.assertEqual(deps[field], expected[key][0][field])
            for key, solo in report["solo"].items():
                raw = solo["outputs"][key]["raw"]
                directory = base/("solo-"+key)
                for name, suffix in (("analysis", "analysis.json"), ("diagnostics", "diagnostics.json"),
                                     ("dependencies", "deps.json"), ("object", "o")):
                    if name in raw:
                        f.blob(directory/("0."+suffix), expected=raw[name])
                cli.compare(solo["outputs"][key], summary[key])
                changed = copy.deepcopy(summary[key])
                changed["observed"]["diagnosticsSha256"] = "0"*64
                with self.assertRaises(ValueError):
                    cli.compare(solo["outputs"][key], changed)


if __name__ == "__main__":
    unittest.main()

