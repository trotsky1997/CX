#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""H2 physical barriers, scheduling and published observations."""
import copy
import json
import os
import subprocess
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import s40header_analysis as cli
import s40header_analysis_objects as objects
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


    def test_repeated_parent_crossing_a_broader_root(self):
        live = f.Live([self.root.parent, self.root], {str(self.source): (str(self.root)+"/",)})
        dep = copy.deepcopy(self.dep)
        dep["includeProbes"][0]["path"] = str(self.root/".."/self.root.name/"absent.hpp")
        with self.assertRaises(ValueError):
            live.verify(dep)

    def test_generated_input_and_cache_permission(self):
        dep = dict(self.dep, schema="cxc.native-tu-dependencies.v1", scope="native-tu-dependencies-v1",
                   accepted=True, safety="ordinary-native", object="/a.o", objectBytes=3, cacheable=True,
                   resourceEmbed=True, resourceInputs=[1])
        f.dependencies(dep, str(self.source), object_file=Path("/a.o"), size=3)
        self.assertEqual(objects.eligibility(dep), set())
        self.assertEqual(objects.eligibility(self.dep), {"not-cacheable"})
        volatile = dict(dep, cacheable=False, volatileTime=True)
        self.assertEqual(objects.eligibility(volatile), {"volatile-time", "not-cacheable"})
        self.assertIn("module-input", objects.eligibility(dict(dep, inputs=[dict(path="/p.bmi")])))
        with self.assertRaises(ValueError):
            f.dependencies(dict(dep, volatileTime=True), str(self.source), object_file=Path("/a.o"), size=3)
        old = self.live()
        old.verify(dep)
        self.header.write_bytes(b"generated new payload")
        self.assertEqual(self.live().changes(dep), ["dependency-content"])
        with self.assertRaises(ValueError):
            old.barrier()

    def test_workspace_and_external_flags(self):
        key = "x1-0002"
        raw = {key: dict(cwd="/old", source="/old/src/a.cpp",
                         argv=["-I/old/support", "-I", "/old/include", "-I/old2",
                               '-DPRINT="/old"', "-c", "/old/src/a.cpp"])}
        mapping = objects.workspace_map(["x1="+str(self.root)], raw)
        new = objects.relocate(raw, mapping)
        self.assertEqual(new[key]["cwd"], str(self.root))
        self.assertEqual(new[key]["source"], str(self.root/"src/a.cpp"))
        self.assertEqual(new[key]["argv"], ["-I"+str(self.root/"support"), "-I", str(self.root/"include"),
                                            "-I/old2", '-DPRINT="/old"', "-c", new[key]["source"]])
        self.assertEqual(raw[key]["source"], "/old/src/a.cpp")
        link = self.root.parent/"alias"
        link.symlink_to(self.root)
        for item in ("n2="+str(self.root), "x1=.", "x1=/", "x1="+str(link), "x1="+str(self.source)):
            with self.assertRaises(ValueError):
                objects.workspace_map([item], raw)

    def test_macro_order_and_sdk_identity(self):
        settings = dict(defines=["FIRST", "SECOND"], size=12)
        sdk = dict(driver=dict(path="/sdk/bin/cxc", inode=17), sdkSha256="original")
        self.assertFalse(objects.contexts(settings, settings, sdk, sdk))
        changes = objects.contexts(settings, dict(settings, defines=["SECOND", "FIRST"]), sdk, sdk)
        self.assertEqual(changes, {"arguments"})
        self.assertEqual(objects.contexts(settings, settings, sdk, dict(sdk, sdkSha256="edited")), {"sdk"})
        replacement = dict(sdk, driver=dict(sdk["driver"], inode=18))
        self.assertEqual(objects.contexts(settings, settings, sdk, replacement), {"driver", "sdk"})

    def test_compile_only_cli(self):
        cp = subprocess.run([sys.executable, "-B", str(Path(cli.__file__).resolve()),
                             "--inventory", "unused", "--compiler", "unused", "--units", "x1-0497",
                             "--reuse-objects", "--mode", "analysis", "--directory", "unused"],
                            capture_output=True)
        self.assertEqual(cp.returncode, 2)
        self.assertIn(b"only admits compile actions", cp.stderr)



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

    @unittest.skipUnless(os.getenv("S40HEADER_BATCH") and os.getenv("S40HEADER_CXC") and
                         os.getenv("S40HEADER_SCRATCH"), "use the original Linux installation")
    def test_compile_reuse(self):
        self.live_reuse("compile", "S40HEADER_SCRATCH")

    @unittest.skipUnless(os.getenv("S40HEADER_BATCH") and os.getenv("S40HEADER_CXC") and
                         os.getenv("S40HEADER_ANALYSIS_SCRATCH"), "use the completion-capable Linux installation")
    def test_analysis_reuse(self):
        self.live_reuse("analysis", "S40HEADER_ANALYSIS_SCRATCH")

    def live_reuse(self, mode, scratch):
        """Run only five production TUs. Edit private byte copies, never the original graph."""
        analysis = mode == "analysis"
        root = Path(os.environ[scratch]).absolute()
        root.mkdir()
        ws = root/"workspace"
        ws.mkdir()
        base = Path(os.environ["S40HEADER_BATCH"]).resolve()/"cxanalysis-2"
        digest = os.getenv("S40HEADER_PROOF_SHA256",
                           "5396217d522d7cd8b8fdfe8fb07691948361c2cc18f7474d0bb73dcc3aad5ea2")
        prior = f.decode(f.blob(base/"receipt.json", expected=digest))
        keys = ["x1-0497", "x1-0498", "x1-0499", "n2-0092", "n2-0093"]
        self.assertEqual(prior["selection"], keys)
        frozen = cli.selection(self.inventory, keys)
        groups = objects.bindings(base, prior, frozen)
        origin = Path(frozen[keys[0]]["cwd"])
        copied = {}
        for name, group in groups.items():
            for key in group["outputs"]:
                if not key.startswith("x1-"):
                    continue
                dep = objects.row(Path(name), group, key, frozen)
                for item in dep["inputs"]:
                    file = Path(item["path"])
                    if not file.is_relative_to(origin):
                        continue
                    rel = file.relative_to(origin)
                    self.assertNotIn("..", rel.parts)
                    if rel in copied:
                        self.assertEqual(copied[rel], item["sha256"])
                        continue
                    data = f.blob(file, expected=item["sha256"])
                    target = ws/rel
                    target.parent.mkdir(exist_ok=True, parents=True)
                    with target.open("xb") as stream:
                        stream.write(data)
                    self.assertFalse(target.samefile(file))
                    copied[rel] = item["sha256"]
        (root/"copies.json").write_bytes(f.encode({str(k): v for k, v in copied.items()}))
        command = [sys.executable, "-B", str(Path(cli.__file__).resolve()), "--inventory", str(self.inventory),
                   "--compiler", os.environ["S40HEADER_CXC"], "--units", *keys, "--mode", mode,
                   "--workspace", "x1="+str(ws), "--allow-source-edits",
                   "--reuse-analyses" if analysis else "--reuse-objects"]
        proofs = {}

        def invoke(name, old=None, fresh=None, *, audit=False, failure=False):
            args = list(command)
            compare = analysis and name == "cold"
            if compare:
                args += ["--verify-solo", keys[1]]
            target = root/name
            if old:
                args += ["--previous", str(root/old/"receipt.json"), "--previous-sha256", proofs[old]]
            args += ["--audit-only"] if audit else ["--directory", str(target)]
            cp = subprocess.run(args, capture_output=True, timeout=900)
            target.with_suffix(".log").write_bytes(cp.stdout)
            target.with_suffix(".err").write_bytes(cp.stderr)
            target.with_suffix(".argv.json").write_bytes(f.encode(args))
            if failure:
                self.assertNotEqual(cp.returncode, 0)
                self.assertFalse((target/"receipt.json").exists())
                return
            self.assertEqual(cp.returncode, 0, cp.stderr.decode(errors="replace"))
            summary = f.decode(cp.stdout)
            if audit:
                self.assertEqual((summary["status"], summary["freshActions"]), ("verified-archive", 0))
                return
            proofs[name] = summary["receiptSha256"]
            result = f.decode(f.blob(target/"receipt.json", expected=proofs[name]))
            actual = result["work"]["freshAnalyses" if analysis else "freshCompiles"]
            self.assertEqual(actual, len(fresh)+int(compare), result["reasons"])
            self.assertEqual(result["work"]["reusedAnalyses" if analysis else "reusedObjects"], len(keys)-len(fresh))
            self.assertEqual(result["work"]["requested"], len(keys))
            self.assertEqual({k for k, why in result["reasons"].items() if why}, set(fresh))
            self.assertEqual(bool(result["work"]["driverInvocations"]), bool(fresh))
            self.assertEqual(result["previousSha256"], proofs.get(old))
            return result

        cold = invoke("cold", fresh=keys)
        warm = invoke("warm", "cold", [])
        self.assertEqual(cold["artifacts"], warm["artifacts"])
        key = keys[0]
        source = ws/"src/cps_parse.cpp"
        original = source.read_bytes()
        self.assertIn(b'v.size()<=4096', original)
        includes = b'''#include "cps.hpp"
#if __has_include("cx_h2_override.hpp")
#include "cx_h2_override.hpp"
#endif
#ifndef CX_H2_LIMIT
#define CX_H2_LIMIT 4095
#endif
'''
        source.write_bytes(original.replace(b'#include "cps.hpp"', includes, 1).replace(
            b"v.size()<=4096", b"v.size()<=CX_H2_LIMIT", 1))
        body = invoke("body", "warm", [key])
        self.assertEqual(body["reasons"][key], ["source-content"])
        self.assertIn("dependency" if analysis else "object", body["differences"][key])
        with (ws/"src/cps.hpp").open("ab") as stream:
            stream.write(b"\n#define CX_H2_LIMIT 4094\n")
        header = invoke("header", "body", keys[:3])
        for k in keys[:3]:
            self.assertEqual(header["reasons"][k], ["dependency-content"])
        self.assertIn("dependency" if analysis else "object", header["differences"][key])
        (ws/"src/cx_h2_override.hpp").write_bytes(b"#undef CX_H2_LIMIT\n#define CX_H2_LIMIT 4093\n")
        shadow = invoke("shadow", "header", [key])
        self.assertEqual(shadow["reasons"][key], ["new-shadow"])
        self.assertIn("dependency" if analysis else "object", shadow["differences"][key])

        # Damage one private material. Restore the original even on failure.
        diagnostic = Path(shadow["artifacts"][key]["analysis" if analysis else "diagnostics"])
        self.assertTrue(diagnostic.is_relative_to(root/"shadow"))
        saved = diagnostic.read_bytes()
        try:
            diagnostic.write_bytes(saved+b" ")
            invoke("bad-proof", "shadow", audit=True, failure=True)
            recovered = invoke("recovered", "shadow", [key])
            self.assertEqual(recovered["reasons"][key], ["invalid-material"])
        finally:
            diagnostic.write_bytes(saved)
        mixed = invoke("mixed", "recovered", [])
        invoke("audit", "mixed", audit=True)
        clean = invoke("clean", fresh=keys)
        for k in keys:
            old, new = mixed["artifacts"][k], clean["artifacts"][k]
            if analysis:
                self.assertEqual(f.blob(Path(old["analysis"])), f.blob(Path(new["analysis"])))
                continue
            for part in ("object", "diagnostics"):
                self.assertEqual(Path(old[part]).read_bytes(), Path(new[part]).read_bytes())
            a, b = (f.decode(f.blob(Path(ref["dependencies"]))) for ref in (old, new))
            self.assertEqual(a.pop("object"), old["object"])
            self.assertEqual(b.pop("object"), new["object"])
            self.assertEqual(a, b)
        if not analysis:
            return
        live = source.read_bytes()
        try:
            source.write_bytes(live+b"\nint rejected(){ return not_declared_here; }\n")
            (root/"rejected.cpp").write_bytes(source.read_bytes())
            invoke("rejected", "mixed", failure=True)
            self.assertIn(b"undeclared", (root/"rejected/batch-0.err").read_bytes())
            source.write_bytes(live+b"\nconst char* time_observed(){ return __TIME__; }\n")
            (root/"timed.cpp").write_bytes(source.read_bytes())
            timed = invoke("timed", "mixed", [key])
            envelope = f.decode(f.blob(Path(timed["artifacts"][key]["analysis"])))
            self.assertIs(envelope["eligible"], False)
            self.assertIs(envelope["observation"]["dependencies"]["volatileTime"], True)
            timed_again = invoke("tick", "timed", [key])
            self.assertEqual(timed_again["reasons"][key], ["not-eligible", "volatile-time"])
        finally:
            source.write_bytes(live)
        invoke("restored", "mixed", [])

    @unittest.skipUnless(os.getenv("S40HEADER_REUSE"), "use the transported object reuse run")
    def test_compile_reuse_archive(self):
        self.reuse_archive("compile", "S40HEADER_REUSE")

    @unittest.skipUnless(os.getenv("S40HEADER_CHECKS"), "use the transported completion run")
    def test_analysis_reuse_archive(self):
        self.reuse_archive("analysis", "S40HEADER_CHECKS")

    def reuse_archive(self, mode, name):
        analysis = mode == "analysis"
        root = Path(os.environ[name]).resolve()
        order = [("cold", 5), ("warm", 0), ("body", 1), ("header", 3),
                 ("shadow", 1), ("recovered", 1), ("mixed", 0), ("clean", 5)]
        if analysis:
            order += [("timed", 1), ("tick", 1), ("restored", 0)]
        prior = None
        digests, archived = {}, {}
        for label, count in order:
            digest = f.decode(f.blob(root/(label+".log")))["receiptSha256"]
            report = f.decode(f.blob(root/label/"receipt.json", expected=digest))
            archived[label] = report
            if label == "clean":
                prior = None
            if label in {"restored", "timed"}:
                prior = digests["mixed"]
            self.assertEqual(report["previousSha256"], prior)
            digests[label] = prior = digest
            extra = int(analysis and label == "cold")
            self.assertEqual(report["work"]["freshAnalyses" if analysis else "freshCompiles"], count+extra)
            self.assertEqual(report["work"]["reusedAnalyses" if analysis else "reusedObjects"], 5-count)
            frozen = cli.selection(self.inventory, report["selection"])
            actions = objects.relocate(frozen, report["settings"]["workspace"])
            origin = Path(report["directory"])
            groups = objects.bindings(origin, report, actions, mode)
            if extra:
                self.assertEqual(list(report["solo"]), ["x1-0498"])
                solo = report["solo"]["x1-0498"]["outputs"]["x1-0498"]
                f.blob(root/label/"solo-x1-0498/0.analysis.json", expected=solo["raw"]["analysis"])
                self.assertEqual(solo["raw"], report["artifacts"]["x1-0498"]["sha256"])
            for path, group in groups.items():
                folder = root/Path(path).relative_to(origin.parent)
                objects.batch_proof(folder, group, analysis)
                for key, out in group["outputs"].items():
                    idx = group["keys"].index(key)
                    if analysis:
                        source = actions[key]["source"]
                        dep, raw, obs = cli.result(folder, idx, source, True, completion=True)
                        self.assertEqual(out, dict(raw=raw, observed=obs))
                        self.assertIs(dep["cacheable"], False)
                        timed = label in {"timed", "tick"} and key == "x1-0497"
                        self.assertIs(obs["completionEligible"], not timed)
                        expected = {"volatile-time", "not-eligible"} if timed else set()
                        self.assertEqual(objects.eligibility(dep, obs), expected)
                        self.assertFalse(set(report["differences"][key]) & {"interface", "implementation"})
                        if timed:
                            doc = f.decode(f.blob(folder/f"{idx}.analysis.json"))
                            with self.assertRaises(ValueError):
                                f.completion(dict(doc, eligible=True), source)
                        continue
                    obj = f.blob(folder/f"{idx}.o", expected=out["raw"]["object"])
                    diag = f.decode(f.blob(folder/f"{idx}.diagnostics.json", expected=out["raw"]["diagnostics"]))
                    dep = f.decode(f.blob(folder/f"{idx}.deps.json", expected=out["raw"]["dependencies"]))
                    source = actions[key]["source"]
                    obs = f.dependencies(dep, source, object_file=Path(path)/f"{idx}.o", size=len(obj))
                    obs.update(objectSha256=f.inputs.digest(obj), diagnosticsSha256=f.diagnostics(diag, source))
                    self.assertEqual(obs, out["observed"])
                    self.assertFalse(objects.eligibility(dep))
        self.assertEqual(archived["cold"]["artifacts"], archived["warm"]["artifacts"])
        key = "x1-0497"
        self.assertEqual(archived["body"]["reasons"][key], ["source-content"])
        self.assertEqual(archived["shadow"]["reasons"][key], ["new-shadow"])
        self.assertEqual(archived["recovered"]["reasons"][key], ["invalid-material"])
        self.assertEqual([["dependency-content"]]*3, [r for r in archived["header"]["reasons"].values() if r])
        for k, ref in archived["mixed"]["artifacts"].items():
            for part in (("analysis",) if analysis else ("object", "diagnostics")):
                self.assertEqual(ref["sha256"][part], archived["clean"]["artifacts"][k]["sha256"][part])
        if analysis:
            self.assertFalse((root/"rejected/receipt.json").exists())
            self.assertIn(b"undeclared", (root/"rejected/batch-0.err").read_bytes())
            self.assertEqual(archived["tick"]["reasons"][key], ["not-eligible", "volatile-time"])
            original = archived["mixed"]["artifacts"][key]["analysis"]
            doc = f.decode(f.blob(root/Path(original).relative_to(origin.parent)))
            source = actions[key]["source"]
            with self.assertRaises(ValueError):
                f.completion(doc["observation"], source)
            for field, value in (("scope", "same-name"), ("schema", "cxc.native-analysis.v1"),
                                 ("complete", False), ("eligible", 1), ("extra", True)):
                with self.assertRaises(ValueError, msg=field):
                    f.completion(dict(doc, **{field: value}), source)
            self.assertIs(doc["observation"]["reusable"], False)
            doc["observation"]["reusable"] = True
            with self.assertRaises(ValueError):
                f.completion(doc, source)
        self.assertTrue((root/"bad-proof.err").stat().st_size)
        self.assertEqual(f.decode(f.blob(root/"audit.log"))["freshActions"], 0)
        for field in ("macro", "cwd", "object", "order", "phase", "status", "member"):
            changed = copy.deepcopy(archived["mixed"])
            group = next(iter(changed["retained"].values()))
            if field == "macro":
                changed["settings"]["defines"] = ["INJECTED=1"]
            elif field == "cwd":
                group["cwd"] = "/different"
            elif field == "object":
                changed["artifacts"][key]["analysis" if analysis else "object"] += ".new"
            elif field == "order":
                group["argv"].reverse()
            elif field == "phase":
                changed["settings"]["mode"] = "compile" if analysis else "analysis"
            elif field == "status":
                changed["status"] = "rejected"
            else:
                group["outputs"].popitem()
            with self.assertRaises(ValueError, msg=field):
                objects.bindings(Path(changed["directory"]), changed, actions, mode)


if __name__ == "__main__":
    unittest.main()

