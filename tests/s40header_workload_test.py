#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""H3 workload regressions. No timing measurements or access to the recorded guest paths."""

from collections import defaultdict
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import s40header_workload as plan
from s40header_workload import cases


def nodes(count):
    return [{"key": f"x1-{i:04d}", "source": "same.cpp" if i < 2 else f"{i}.cpp",
             "requires": [], "module": {"module": str(i)}} for i in range(count)]


def files(root):
    return {p.relative_to(root): p.read_bytes() for p in root.rglob("*") if p.is_file()}


class GraphTest(unittest.TestCase):
    def test_physical_ranking_and_complete_denominator(self):
        actions = plan.wire(nodes(20))
        keys = list(actions)
        def header(n, members, where="private"):
            return {"physical": n, "path": f"h{n}", "aliases": ["left", "right"], "role": "header",
                    "locations": where, "inputActions": len(members), "consumers": members}
        headers = {1: header(1, keys[:2]), 2: header(2, keys[1:3]), 3: header(3, keys[-1:]),
                   4: header(4, keys[2:10], "system")}
        out = plan.populations(actions, headers)
        self.assertEqual(out["sources"], 19)
        self.assertEqual(out["all"]["actions"], keys)
        self.assertEqual(out["highFanout"]["physical"], [4, 1, 2])
        self.assertEqual(out["highFanout"]["actions"], keys[:10])
        self.assertEqual(out["highFanoutWithoutSystem"]["actions"], keys[:3])

    def test_ordered_diamond(self):
        rows = nodes(4)
        keys = [r["key"] for r in rows]
        rows[0]["requires"] = [keys[2], keys[1]]
        rows[1]["requires"] = rows[2]["requires"] = [keys[3]]
        actions = plan.wire(rows)
        self.assertEqual(plan.schedule(actions, [keys[0]]), [keys[3], keys[2], keys[1], keys[0]])
        self.assertEqual(rows[3]["downstream"], keys[:3])
        self.assertEqual(plan.closure(actions, [keys[2]], "dependents"), [keys[0], keys[2]])

    def test_bad_edges(self):
        rows = nodes(2)
        rows[0]["requires"] = [rows[1]["key"]]
        rows[1]["requires"] = [rows[0]["key"]]
        with self.assertRaisesRegex(ValueError, "cycle"):
            plan.wire(rows)
        with self.assertRaisesRegex(ValueError, "provider"):
            plan.wire(rows[:1])
        with self.assertRaisesRegex(ValueError, "duplicate"):
            plan.wire([rows[0], rows[0]])

    def test_registration_tamper(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            item = root / "actions.json"
            item.write_text("original")
            plan.dump(root, "manifest.json", {"schema": plan.SCHEMA, "measured": False, "reusable": False,
                                              "files": {item.name: plan.inputs.stamp(item)}})
            sha = plan.inputs.stamp(root / "manifest.json")
            plan.verify(root, sha)
            item.write_text("truncated")
            with self.assertRaises(ValueError):
                plan.verify(root, sha)
            item.unlink()
            with self.assertRaises(ValueError):
                plan.verify(root, sha)
            with self.assertRaises(ValueError):
                plan.verify(root, "0" * 64)


class Cases(unittest.TestCase):
    def test_edit_restore_and_reject_drift(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            for kind in cases.SHAPES:
                for n in cases.WIDTHS:
                    with self.subTest(shape=kind, width=n):
                        data, point = cases.build_shape(kind, n)
                        self.assertEqual((data, point), cases.build_shape(kind, n))
                        self.assertEqual(len(point["actions"]), 8)
                        out = root / f"{kind}-{n}"
                        for rel, text in data.items():
                            path = out / rel
                            path.parent.mkdir(parents=True, exist_ok=True)
                            path.write_bytes(text.encode())
                        before = files(out)
                        for change in point["changes"].values():
                            cases.replace_file(out, change, False)
                            current = out / change["path"]
                            self.assertEqual(plan.inputs.stamp(current), change["afterSha256"])
                            with self.assertRaises(ValueError):
                                cases.replace_file(out, change, False)
                            cases.replace_file(out, change, True)
                            self.assertEqual(files(out), before)
                        mutation = point["changes"]["single-implementation"]
                        current = out / mutation["path"]
                        current.write_text("unexpected")
                        with self.assertRaises(ValueError):
                            cases.replace_file(out, mutation, False)
                        self.assertEqual(current.read_text(), "unexpected")

    def test_no_alias_or_path_escape(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "copy").mkdir()
            (root / "outside").write_text("original")
            change = cases.patch("../outside", b"original", "original", "edited")
            with self.assertRaises(ValueError):
                cases.replace_file(root / "copy", change, False)
            change["path"] = "alias"
            alias = root / "copy/alias"
            alias.symlink_to(root / "outside")
            with self.assertRaises(ValueError):
                cases.replace_file(root / "copy", change, False)
            alias.unlink()
            os.link(root / "outside", alias)
            with self.assertRaises(ValueError):
                cases.replace_file(root / "copy", change, False)
            self.assertEqual((root / "outside").read_text(), "original")

    @unittest.skipUnless(shutil.which("clang++"), "Clang checks the generated C++ inputs")
    def test_every_growth_point(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            cases.generate(root)
            matrix = json.loads((root / "index.json").read_bytes())
            self.assertEqual(len(matrix), 20)
            for key, point in matrix.items():
                expected, work = point["perAction"], root / key
                for row in point["actions"][:2 if point["shape"] == "branch" else 1]:
                    flags = [s for s in row["flags"] if s.startswith(("-I", "-D"))]
                    cmd = ["clang++", "-nostdinc", "-std=c++20", *flags, "-H", "-E", "-dI", row["source"]]
                    proc = subprocess.run(cmd, cwd=work, check=True, capture_output=True, text=True)
                    headers = [line.split(" ", 1)[1] for line in proc.stderr.splitlines()
                               if line.startswith(".") and line.endswith((".hpp", ".inc"))]
                    requests = sum(s.startswith("#include ") for s in proc.stdout.splitlines())
                    self.assertEqual((requests, len(headers), len(set(headers))),
                                     (expected["requests"], expected["entries"], expected["uniqueIncluded"]), key)
                    self.assertIn("late/priority.hpp", headers)

    @unittest.skipUnless(shutil.which("clang++"), "Clang links the generated functional oracles")
    def test_linked_behavior(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            cases.generate(root)
            matrix = json.loads((root / "index.json").read_bytes())
            for shape in cases.SHAPES:
                key = shape + "-32"
                work, point = root / key, matrix[key]
                for state in ("base", *point["changes"]):
                    edit = point["changes"].get(state)
                    if edit:
                        cases.replace_file(work, edit, False)
                    groups = defaultdict(list)
                    declarations, conditions = [], []
                    for row in point["actions"]:
                        groups[tuple(f for f in row["flags"] if f.startswith(("-D", "-I")))].append(row["source"])
                        declarations.append(f'extern "C" int {row["symbol"]}();')
                        conditions.append(f'{row["symbol"]}() == {row["expected"][state]}')
                    for flags, sources in groups.items():
                        subprocess.run(["clang++", "-std=c++20", "-nostdinc", *flags, "-c", *sources],
                                       cwd=work, check=True)
                    (work / "oracle.cpp").write_text("\n".join(declarations) +
                                                     "\nint main(){return !(" + " && ".join(conditions) + ");}\n")
                    objs = [str(Path(row["source"]).with_suffix(".o")) for row in point["actions"]]
                    subprocess.run(["clang++", "oracle.cpp", *objs, "-o", "check"], cwd=work, check=True)
                    subprocess.run(["./check"], cwd=work, check=True)
                    if edit:
                        cases.replace_file(work, edit, True)


@unittest.skipUnless(os.environ.get("CX_S40HEADER_WORKLOAD"), "supply the frozen registry")
class Registered(unittest.TestCase):
    def test_all_actions_and_fallbacks(self):
        directory = Path(os.environ["CX_S40HEADER_WORKLOAD"])
        manifest = plan.verify(directory, os.environ["CX_S40HEADER_WORKLOAD_SHA256"])
        original = json.loads((directory / "actions.json").read_bytes())
        changes = json.loads((directory / "changes.json").read_bytes())
        self.assertEqual(sum(map(len, original.values())), 1680)
        for g, count in (("n2", 722), ("x1", 958)):
            keys = [plan.name(g, i) for i in range(count)]
            cohorts = json.loads((directory / f"{g}.cohorts.json").read_bytes())
            self.assertEqual(cohorts["all"]["actions"], keys)
            self.assertEqual(sorted(cohorts["all"]["schedule"]), keys)
            self.assertEqual([r["key"] for r in original[g]], keys)
            self.assertEqual(sum(len(r["requires"]) for r in original[g]), 0 if g == "n2" else 27)
            self.assertEqual(manifest["graphs"][g]["uniqueSources"], 722 if g == "n2" else 933)
            shadow = changes[g + ".missing-candidate-insert"]
            self.assertEqual(sorted({w["key"] for w in shadow["witnesses"]}), shadow["observedActions"])
        providers = {row["key"] for row in original["x1"] if row["module"]}
        self.assertEqual(len(providers), 20)
        self.assertTrue(providers.issubset(changes["x1.module-header"]["observedActions"]))

    @unittest.skipUnless(os.environ.get("CX_S40HEADER_BLOOD"), "supply the inspected S40blood tree")
    def test_real_edits_on_private_copies(self):
        registry = Path(os.environ["CX_S40HEADER_WORKLOAD"])
        source = Path(os.environ["CX_S40HEADER_BLOOD"])
        changes = json.loads((registry / "changes.json").read_bytes())
        for key, spec in changes.items():
            change = spec["change"]
            with tempfile.TemporaryDirectory() as tmp:
                workspace = Path(tmp)
                path = spec.get("fallback", change["path"])
                (workspace / path).parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(source / ("CX" if spec["graph"] == "x1" else "CXC") / path, workspace / path)
                original = files(workspace)
                cases.edit(registry, workspace, key, False)
                self.assertEqual(plan.inputs.stamp(workspace / change["path"]), change["afterSha256"])
                cases.edit(registry, workspace, key, True)
                self.assertEqual(files(workspace), original)

    @unittest.skipUnless(os.environ.get("CX_S40HEADER_BLOOD") and shutil.which("clang++"),
                         "Clang and the inspected S40blood tree are required")
    def test_shadow_search_and_restore(self):
        # Exercise the original directive with the same relevant search order.
        # These small host preprocesses do not stand in for the Native population.
        registry = Path(os.environ["CX_S40HEADER_WORKLOAD"])
        changes = json.loads((registry / "changes.json").read_bytes())
        source = Path(os.environ["CX_S40HEADER_BLOOD"]).resolve()
        for graph, project, owner, flags in (
            ("n2", "CXC", "dev/src/lowir/name_table.h", ["-Idev/src"]),
            ("x1", "CX", "src/cx.hpp", ["-Isrc", "-Isupport", "-I" + str(source / "CX/third_party/include")]),
        ):
            name = graph + ".missing-candidate-insert"
            spec, original = changes[name], source / project
            witness = spec["witnesses"][0]
            directive = (original / owner).read_text().splitlines()[witness["line"] - 1]
            self.assertIn(witness["name"], directive)
            with self.subTest(graph=graph), tempfile.TemporaryDirectory() as tmp:
                workspace = Path(tmp)
                fallback = workspace / spec["fallback"]
                fallback.parent.mkdir(parents=True)
                shutil.copyfile(original / spec["fallback"], fallback)
                if graph == "x1":
                    for header in (original / "support/cx").glob("json_*.hpp"):
                        if header.name != fallback.name:
                            shutil.copyfile(header, fallback.parent / header.name)
                unit = workspace / Path(owner).parent / "case.cpp"
                unit.parent.mkdir(exist_ok=True)
                # The N2 lookup also occurs after the fallback was entered under another spelling.
                previous = '#include "../support/memory/arena.h"\n' if graph == "n2" else ""
                unit.write_text(previous + directive + "\n" + directive + "\n")

                def preprocess():
                    out = subprocess.run(["clang++", "-std=c++20", "-E", "-P", *flags, str(unit)],
                                         cwd=workspace, capture_output=True)
                    self.assertEqual(out.returncode, 0, out.stderr.decode(errors='replace'))
                    return out.stdout

                marker = ("namespace cx_h3_" + graph).encode()
                base = preprocess()
                self.assertNotIn(marker, base)
                cases.edit(registry, workspace, name, False)
                self.assertEqual(preprocess().count(marker), 1)
                cases.edit(registry, workspace, name, True)
                self.assertEqual(preprocess(), base)


if __name__ == "__main__":
    unittest.main()
