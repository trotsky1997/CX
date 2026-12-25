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

FIXTURE=Path(__file__).resolve().parents[2]/"fixtures/snapshot-cursor-contract.json"

def fixture():
    views=json.loads(FIXTURE.read_text())["snapshots"]
    return views

class Contract(unittest.TestCase):
    def test_explicit_consistent_flags_and_invalid_claims(self):
        with tempfile.TemporaryDirectory() as temp:
            db=database.connect(Path(temp)/"catalog.sqlite")
            self.addCleanup(db.close)
            database.migrate(db)
            views=fixture()
            ingest_view.ingest_and_publish(db,views["S1"],snapshot="S1")
            paths=((),("manifest",),("coverage",),("manifest","sources",0),
                   ("manifest","sources",0,"coverage"),("records",0),("records",0,"package"),("records",0,"observed"))
            for n,path in enumerate(paths):
                good=copy.deepcopy(views["S2"])
                node=good
                for key in path: node=node.setdefault(key,{}) if isinstance(node,dict) else node[key]
                for key,value in (("consumptionAllowed",True),("resolverAuthorized",None),
                                  ("materialized",1),("metadataOnly",False)):
                    node[key]=value
                    with self.assertRaisesRegex(ValueError,"contradictory metadata-only declaration"):
                        ingest_view.stage_view(db,good,snapshot=f"bad{n}",channel="local",expected="S1")
                    del node[key]
            self.assertEqual(db.execute("SELECT active_snapshot FROM publication_channel").fetchone(),("S1",))
            self.assertEqual(db.execute("SELECT count(*) FROM snapshot").fetchone(),(1,))
            self.assertEqual(db.execute("SELECT count(*) FROM observation").fetchone(),(3,))
            # Unknown absent flag is not turned into a positive authorization.
            good=copy.deepcopy(views["S2"])
            good.update(consumptionAllowed=False,materialized=False)
            good["records"][0].setdefault("observed",{}).update(resolverAuthorized=False,metadataOnly=True)
            ingest_view.ingest_and_publish(db,good,snapshot="S2",expected="S1")
            self.assertEqual(db.execute("SELECT active_snapshot FROM publication_channel").fetchone(),("S2",))

if __name__=="__main__": unittest.main()
