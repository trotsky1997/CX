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
import variant_query

FIXTURE=Path(__file__).resolve().parents[2]/"fixtures/snapshot-cursor-contract.json"

def views():
    data=json.loads(FIXTURE.read_text())["snapshots"]
    for view in data.values():
        a=next(r for r in view["records"] if r["id"]=="A-r1")
        for name,variant in (("unknown-abi",{"architecture":"x64"}),("empty-abi",{"abi":""}),("no-variant",None)):
            row=copy.deepcopy(a)
            row["id"]=name
            row["identity"]["name"]=name
            row["package"]["name"]=name
            row["identity"]["variant"]=variant
            view["records"].append(row)
    return data

class Unit(unittest.TestCase):
    def test_typed_exact_pin_and_cursor(self):
        with tempfile.TemporaryDirectory() as temp:
            path=Path(temp)/"catalog.sqlite"
            writer=database.connect(path)
            self.addCleanup(writer.close)
            database.migrate(writer)
            data=views()
            ingest_view.ingest_and_publish(writer,data["S1"],snapshot="S1")
            reader=database.connect(path,readonly=True)
            self.addCleanup(reader.close)
            first=variant_query.variant_abi_page(reader,"S1","known","abi-one",limit=2)
            self.assertEqual([r["recordId"] for r in first["items"]],["A-r1","B-r1"])
            cursor=first["nextCursor"]
            ingest_view.ingest_and_publish(writer,data["S2"],snapshot="S2",expected="S1")
            tail=variant_query.variant_abi_page(reader,"S1","known","abi-one",limit=2,cursor=cursor)
            self.assertEqual([r["recordId"] for r in tail["items"]],["C-r1"])
            self.assertIsNone(tail["nextCursor"])
            for state,value,expected in (("unknown",None,["unknown-abi"]),("known","",["empty-abi"]),("not-applicable",None,[]),("known","ABI-ONE",[])):
                page=variant_query.variant_abi_page(reader,"S2",state,value)
                self.assertEqual([r["recordId"] for r in page["items"]],expected)
                self.assertFalse(page["compatibilityEvaluated"])
                self.assertFalse(page["coverage"]["complete"])
            for snap,state,value,limit,position in (("S2","known","abi-one",2,cursor),("S1","known","abi-two",2,cursor),
                    ("S1","known","abi-one",3,cursor),("S1","known","abi-one",2,{**cursor,"after":["unknown-abi","current-local-view"]})):
                with self.assertRaises(ValueError): variant_query.variant_abi_page(reader,snap,state,value,limit=limit,cursor=position)
            with self.assertRaises(ValueError): variant_query.variant_abi_page(reader,"S1","unknown","")
            with self.assertRaises(ValueError): variant_query.variant_abi_page(reader,"S1","known",None)
            with self.assertRaises(ValueError): variant_query.variant_abi_page(reader,"S1","known","abi-one",limit=0)
            with self.assertRaises(ValueError): variant_query.variant_abi_page(writer,"S1","known","abi-one")
            self.assertFalse(reader.in_transaction)

if __name__=="__main__": unittest.main()
