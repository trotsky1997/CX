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
import feature_query

FIXTURE=Path(__file__).resolve().parents[2]/"fixtures/snapshot-cursor-contract.json"

def views():
    data=json.loads(FIXTURE.read_text())["snapshots"]
    for view in data.values():
        for row in view["records"]:
            name="SSL" if row["id"]=="C-r2" else "ssl"
            metadata=row["package"].setdefault("metadata",{})
            metadata["features"]={name:{"description":row["id"]}}
            if row["id"] in ("A-r1","AA-r1"): metadata["default-features"]=[name]
            if row["id"]=="B-r1": metadata["default-features"]=[]
    return data

class Unit(unittest.TestCase):
    def test_exact_pin_keyset_and_negative(self):
        with tempfile.TemporaryDirectory() as temp:
            path=Path(temp)/"catalog.sqlite"
            writer=database.connect(path)
            self.addCleanup(writer.close)
            database.migrate(writer)
            data=views()
            ingest_view.ingest_and_publish(writer,data["S1"],snapshot="S1")
            reader=database.connect(path,readonly=True)
            self.addCleanup(reader.close)
            first=feature_query.feature_page(reader,"S1","ssl",limit=2)
            self.assertEqual([r["recordId"] for r in first["items"]],["A-r1","B-r1"])
            self.assertFalse(first["coverage"]["complete"])
            self.assertFalse(first["consumptionAllowed"])
            cursor=first["nextCursor"]
            ingest_view.ingest_and_publish(writer,data["S2"],snapshot="S2",expected="S1")
            second=feature_query.feature_page(reader,"S1","ssl",limit=2,cursor=cursor)
            self.assertEqual([r["recordId"] for r in second["items"]],["C-r1"])
            self.assertIsNone(second["nextCursor"])
            for snap,name,limit,position in (("S2","ssl",2,cursor),("S1","SSL",2,cursor),("S1","ssl",3,cursor),
                    ("S1","ssl",2,{**cursor,"after":["not-observed","current-local-view"]})):
                with self.assertRaises(ValueError): feature_query.feature_page(reader,snap,name,limit=limit,cursor=position)
            with self.assertRaises(ValueError): feature_query.feature_page(reader,"missing","ssl")
            with self.assertRaises(ValueError): feature_query.feature_page(reader,"S1","ssl",limit=0)
            with self.assertRaises(ValueError): feature_query.feature_page(writer,"S1","ssl")
            self.assertEqual(feature_query.feature_page(reader,"S2","not-known")["items"],[])
            self.assertFalse(reader.in_transaction)

if __name__=="__main__": unittest.main()
