# SPDX-License-Identifier: Apache-2.0
import copy
import json
from pathlib import Path
import sys
import tempfile
import unittest
sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
import database
import ingest_view
import export_view

FIXTURE=Path(__file__).resolve().parents[2]/"fixtures/snapshot-cursor-contract.json"

def views():
    data=json.loads(FIXTURE.read_text())["snapshots"]
    # Same provider and registry, distinct declared scope and stable record.
    for view in data.values():
        source=copy.deepcopy(next(s for s in view["manifest"]["sources"] if s["provider"]=="fixture-c"))
        row=copy.deepcopy(next(r for r in view["records"] if r["identity"]["provider"]=="fixture-c"))
        source["id"]+=":alternate"
        source["coverage"]["scope"]="alternate"
        row["id"]+=":alternate"
        row["sourceIds"]=[source["id"]]
        view["manifest"]["sources"].append(source)
        view["records"].append(row)
    return data

SCOPE=("fixture-c","local","current-local-view")

class Scope(unittest.TestCase):
    def test_explicit_exact_scope_and_budget(self):
        with tempfile.TemporaryDirectory() as temp:
            path=Path(temp)/"catalog.sqlite"
            writer=database.connect(path)
            self.addCleanup(writer.close)
            database.migrate(writer)
            data=views()
            ingest_view.ingest_and_publish(writer,data["S1"],snapshot="S1")
            reader=database.connect(path,readonly=True)
            self.addCleanup(reader.close)
            chosen=export_view.export_snapshot(reader,"S1",source_scope=SCOPE,max_rows=1)
            self.assertEqual([r["id"] for r in chosen["records"]],["C-r1"])
            self.assertEqual(chosen["coverage"]["selection"],dict(zip(("provider","registry","scope"),SCOPE)))
            self.assertFalse(chosen["coverage"]["complete"])
            alternate=export_view.export_snapshot(reader,"S1",source_scope=("fixture-c","local","alternate"),max_rows=1)
            self.assertEqual([r["id"] for r in alternate["records"]],["C-r1:alternate"])
            for bad in (("fixture-c","local"),("fixture-c","local",""),("fixture-c","local","missing"),("FIXTURE-C","local","current-local-view")):
                with self.assertRaises(ValueError): export_view.export_snapshot(reader,"S1",source_scope=bad)
            with self.assertRaisesRegex(ValueError,"row budget"): export_view.export_snapshot(reader,"S1",max_rows=1)
            self.assertFalse(reader.in_transaction)

if __name__=="__main__": unittest.main()
