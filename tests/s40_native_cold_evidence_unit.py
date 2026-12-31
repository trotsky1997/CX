#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Whole-graph counters and P1689 / CXC agreement for the X1 cold gate."""
from copy import deepcopy
import hashlib
import json
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from native_bootstrap_evidence import EvidenceError, cold_incremental_work, cold_scan_binding


class ColdWork(unittest.TestCase):
    def test_must_commit_all_three_kinds_of_records(self):
        cache = dict(scope="native-incremental-cache-validation-v1", receiptWrites=1,
                     recordsStored=4, recordRequests=4, matchHits=0, unchangedReceipts=0, commitRequests=1)
        work = dict(schema="cx-native-incremental/1", scope="ordinary-native",
                    compiledUnits=2, compilerActions=2, reusedUnits=0, archiveActions=1,
                    linkActions=1, batchActions=0, receiptSaved=True, reusedLink=False, cacheWork=cache)
        report = dict(units=[{}, {}], packageArchives={"lib": "lib.a"}, incremental=work)
        cold_incremental_work(report)
        for obj in (cache, work):
            for field, original in obj.items():
                if field == "cacheWork":
                    continue
                with self.subTest(field=field), self.assertRaises(EvidenceError):
                    try:
                        obj[field] = 0 if original else 1
                        cold_incremental_work(report)
                    finally:
                        obj[field] = original
        for obj, field in ((work, "linkActions"), (cache, "receiptWrites")):
            with self.subTest(field=field), self.assertRaises(EvidenceError):
                try:
                    obj[field] = True
                    cold_incremental_work(report)
                finally:
                    obj[field] = 1

    def test_edition_and_unscanned_source(self):
        source = "/local/ordinary.cpp"
        unit = dict(source=source, moduleScan=None)
        command = ["cxc", "-std=c++29", "-c", source]
        config = dict(cpp=29, native={})
        def check(argv):
            cold_scan_binding(unit, argv, "/local", config, "ordinary.cpp", {})
        check(command)
        for edited in (command + ["-std=c++23"], command + ["--module-ordinary"],
                       command[:1] + command[2:], command[:-1] + ["another.cpp"]):
            with self.subTest(argv=edited), self.assertRaises(EvidenceError):
                check(edited)

    def test_scan_binds_package_options_source_names_and_reexports(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp).resolve()
            rel = "平台.cppm"
            source = str(root / rel)
            base = ["-std=c++29", "-I", "/include", "-c", source]
            encoded = json.dumps(["pkg", rel, base], ensure_ascii=False, separators=(",", ":"))
            target = hashlib.sha256(encoded.encode("utf-8")).hexdigest() + ".o"
            rule = {"primary-output": target,
                    "provides": [{"is-interface": True, "logical-name": "main"}],
                    "requires": [{"logical-name": "a"}, {"logical-name": "z"}],
                    "x-cxc-imports": [{"logical-name": "z", "reexport": True},
                                      {"logical-name": "a", "reexport": False}]}
            report = root / "facts.json"
            report.write_text(json.dumps({"imports": [{"name": "z", "reexport": True},
                                                       {"name": "a", "reexport": False}]}))
            unit = dict(package="pkg", source=source, moduleReport=str(report),
                        moduleScan=dict(version=1, revision=0, rules=[rule]))
            argv = ["cxc", *base, "--module-ordinary", "--module-provider=main"]
            config = dict(cpp=29, native=dict(modules=True, moduleInterfaces={rel: "PUBLIC"}))
            scan = dict(cwd=str(root), argv=["cxc", *base[:-2], "-fmodules-ts", "-E",
                        "-fdeps-format=cxc-p1689r5", "-fdeps-file=/tmp/out.ddi", "-fdeps-target=" + target,
                        "-x", "c++", source, "-o", "/tmp/out.ii"])
            def verify(u, cmd, event):
                scans = {target: event}
                cold_scan_binding(u, cmd, root, config, rel, scans)
                self.assertFalse(scans)
            verify(unit, argv, scan)
            def change_imports(change):
                altered = deepcopy(unit)
                change(altered["moduleScan"]["rules"][0])
                return altered
            bad_units = [
                dict(unit, package="another"),
                dict(unit, moduleScan=None),
                change_imports(lambda row: row["x-cxc-imports"].reverse()),
                change_imports(lambda row: row["x-cxc-imports"][0].update(reexport=1)),
                change_imports(lambda row: row["x-cxc-imports"][0].update(reexport=False)),
                change_imports(lambda row: row["requires"].pop()),
                change_imports(lambda row: row["provides"][0].update({"is-interface": 1})),
                change_imports(lambda row: row.update({"primary-output": "other.o"})),
            ]
            for index, bad in enumerate(bad_units):
                with self.subTest(case=index), self.assertRaises(EvidenceError):
                    verify(bad, argv, scan)
            for pos in (0, 1, 3, -4, -3, -2):
                bad = deepcopy(scan)
                bad["argv"][pos] += ".changed"
                with self.subTest(argument=pos), self.assertRaises(EvidenceError):
                    verify(unit, argv, bad)
            with self.assertRaises(EvidenceError):
                verify(unit, argv + ["-std=c++29"], scan)


if __name__ == "__main__":
    unittest.main()
