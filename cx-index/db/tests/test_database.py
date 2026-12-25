# SPDX-License-Identifier: Apache-2.0
import pathlib
import sqlite3
import sys
import tempfile
import unittest
sys.path.insert(0,str(pathlib.Path(__file__).resolve().parents[1]))
from database import connect,migrate,publish,coordinate,MIGRATIONS
from fixtures import *

class Database(unittest.TestCase):
    def setUp(self):
        self.folder=tempfile.TemporaryDirectory(prefix="cx-index-sqlite-unit-")
        self.path=pathlib.Path(self.folder.name)/"catalog.sqlite3"
        self.db=connect(self.path)
    def tearDown(self):
        self.db.close(); self.folder.cleanup()
    def rejects(self,sql,args=(),message=None):
        with self.assertRaises(sqlite3.IntegrityError) as failure:
            self.db.execute(sql,args)
        if message: self.assertIn(message,str(failure.exception))
    def base(self):
        self.assertEqual(migrate(self.db),4)
        a=identity(self.db,"vcpkg","official","vcpkg:fmt",scheme="version-semver",revision="7")
        b=identity(self.db,"conan","center","conan:fmt",scheme="opaque",revision="rrev-a",abi="msvc")
        c=identity(self.db,"conda","forge","conda:fmt",variant="linux-64",abi="py313")
        return a,b,c
    def test_01_migration_order_and_foreign_keys(self):
        self.assertEqual(migrate(self.db,target=1),1)
        # Actual SQL out-of-order migration must abort, never hide the version.
        with self.assertRaises(sqlite3.IntegrityError):
            self.db.executescript((MIGRATIONS/"0003_dependency_facts.sql").read_text())
        self.db.rollback()
        self.assertEqual(self.db.execute("SELECT migration FROM schema_version").fetchone()[0],1)
        self.assertIsNone(self.db.execute("SELECT name FROM sqlite_schema WHERE name='feature'").fetchone())
        self.assertEqual(migrate(self.db,target=3),3)
        self.assertEqual(migrate(self.db),4)
        self.assertEqual(migrate(self.db),4) # migration runner sees same version, no SQL reapply
        with self.assertRaises(ValueError): migrate(self.db,target=1)
        self.assertEqual(self.db.execute("PRAGMA foreign_keys").fetchone()[0],1)
        self.assertEqual(self.db.execute("PRAGMA journal_mode").fetchone()[0],"wal")
        self.assertEqual(self.db.execute("SELECT format,migration FROM schema_version").fetchone(),("cx-index-db/1",4))
    def test_02_identity_version_variant_and_typed_coordinates(self):
        a,b,c=self.base();db=self.db
        self.assertEqual(db.execute("SELECT count(*) FROM package WHERE canonical_name='fmt'").fetchone()[0],3)
        v=insert(db,"INSERT INTO version(package_id,scheme,raw_version,comparison_family) VALUES(?,?,?,?)",(a["p"],"version-string","1.2.3","opaque"))
        self.assertNotEqual(v,a["v"])
        arm=insert(db,"INSERT INTO variant(revision_id,variant_kind,exact_variant_key,os,arch,abi) VALUES(?,?,?,?,?,?)",
                   (a["r"],"target",known(db,"arm64-linux"),known(db,"linux"),known(db,"arm64"),unknown(db)))
        self.assertNotEqual(arm,a["var"])
        self.assertEqual(db.execute("SELECT count(DISTINCT abi) FROM variant").fetchone()[0],4)
        self.assertEqual(db.execute("SELECT revision_kind,raw_revision,provider_order FROM revision WHERE id=?",(a["r"],)).fetchone(),("port-version",known(db,"7"),7))
        self.assertEqual(db.execute("SELECT revision_kind,raw_revision FROM revision WHERE id=?",(b["r"],)).fetchone(),("recipe-revision",known(db,"rrev-a")))
        self.assertEqual(db.execute("SELECT package_revision FROM artifact WHERE id=?",(b["art"],)).fetchone(),(known(db,"prev-a"),))
        self.assertEqual(db.execute("SELECT variant_kind,exact_variant_key FROM variant WHERE id=?",(c["var"],)).fetchone(),("subdir",known(db,"linux-64")))
        for invalid in ('{}','not json','{"state":"known"}','{"state":"known","value":2}','{"state":"unknown","value":""}','{"value":"","state":"known"}'):
            self.rejects("INSERT INTO package(registry_id,external_id,namespace,canonical_name,kind) VALUES(?,?,?,?,?)",(a["reg"],"bad",invalid,"bad","library"))
        self.assertNotEqual(coordinate(db,"known",""),unknown(db))
        self.rejects("INSERT INTO package(registry_id,external_id,namespace,canonical_name,kind) VALUES(?,?,?,?,?)",(a["reg"],"duplicate",na(db),"fmt","library"))
        self.rejects("INSERT INTO record_identity VALUES(?,?,?,?,?)",("bad-reg",b["reg"],a["r"],a["var"],a["art"]),"inconsistent record ancestry")
        self.rejects("INSERT INTO record_identity VALUES(?,?,?,?,?)",("bad-art",a["reg"],a["r"],arm,a["art"]),"inconsistent record ancestry")
    def test_03_observation_coherent_scope_and_payload(self):
        a,b,c=self.base();db=self.db
        cp=checkpoint(db,a,"first"); cp2=checkpoint(db,a,"second","partial")
        doc,ob=observation(db,a,cp)
        self.rejects("INSERT INTO raw_document(checkpoint_id,locator,media_type) VALUES(?,?,?)",(cp,"bad","test"))
        self.rejects("INSERT INTO raw_document(checkpoint_id,locator,media_type,payload,payload_ref) VALUES(?,?,?,?,?)",(cp,"bad","test",b"a","ref"))
        self.rejects("INSERT INTO observation(checkpoint_id,registry_id,scope_key,stable_id,document_id,ordinal,normalized,observed_at) VALUES(?,?,?,?,?,?,?,?)",(cp2,a["reg"],"scope",a["stable"],doc,1,"{}",STAMP))
        staging(db,"first",None,[(a,cp,ob,"observed")]);staging(db,"second","first",[(a,cp2,ob,"not-observed")])
        self.assertEqual(db.execute("SELECT count(*) FROM snapshot_record WHERE observation_id=? AND capability='metadata-only'",(ob,)).fetchone()[0],2)
        self.rejects("INSERT INTO snapshot_record(snapshot_id,registry_id,scope_key,stable_id,observation_id,availability) VALUES(?,?,?,?,?,?)",("second",b["reg"],"scope",b["stable"],ob,"observed"))
    def test_04_ingest_idempotence_and_terminal_state(self):
        a,b,c=self.base();db=self.db
        cp=checkpoint(db,a,"first"); doc,ob=observation(db,a,cp)
        run=insert(db,"INSERT INTO ingest_run(checkpoint_id,run_key,started_at) VALUES(?,?,?)",(cp,"run-k",STAMP))
        db.execute("INSERT INTO ingest_page VALUES(?,?,?,?,?,?,?,?,?)",(run,0,"page-a",None,"next","complete",STAMP,doc,None))
        self.rejects("INSERT INTO ingest_page VALUES(?,?,?,?,?,?,?,?,?)",(run,1,"page-a","next",None,"complete",STAMP,doc,None))
        # Same idempotence key reads retained receipt; never create a new page.
        self.assertEqual(db.execute("SELECT next_cursor,document_id FROM ingest_page WHERE run_id=? AND page_key=?",(run,"page-a")).fetchone(),("next",doc))
        cp2=checkpoint(db,a,"second"); doc2,ob2=observation(db,a,cp2)
        self.rejects("INSERT INTO ingest_page VALUES(?,?,?,?,?,?,?,?,?)",(run,1,"wrong","next",None,"complete",STAMP,doc2,None),"coherent document")
        self.rejects("UPDATE source_checkpoint SET sealed=1 WHERE id=?",(cp,),"running ingest")
        db.execute("INSERT INTO ingest_page VALUES(?,?,?,?,?,?,?,?,?)",(run,1,"page-b","next",None,"failed",STAMP,None,"missing"))
        self.rejects("UPDATE ingest_run SET state='complete',finished_at=? WHERE id=?",(STAMP,run))
        db.execute("UPDATE ingest_run SET state='partial',finished_at=?,issue='page missing' WHERE id=?",(STAMP,run))
        self.rejects("UPDATE ingest_page SET issue='changed' WHERE run_id=?",(run,))
        self.rejects("INSERT INTO ingest_page VALUES(?,?,?,?,?,?,?,?,?)",(run,2,"late",None,None,"complete",STAMP,doc,None))
    def test_05_publication_and_inferred_partial_rejection(self):
        a,b,c=self.base();db=self.db
        cp=checkpoint(db,a,"first");doc,ob=observation(db,a,cp)
        cp2=checkpoint(db,a,"second","partial")
        db.execute("INSERT INTO publication_channel(channel) VALUES('stable')")
        staging(db,"s1",None,[(a,cp,ob,"observed")]);ready(db,"s1")
        publish(db,"stable","s1",None,manifest("s1"))
        staging(db,"s2","s1",[(a,cp2,ob,"withdrawn")])
        db.execute("INSERT INTO change_event VALUES(?,?,?,?,?,?,?,?,?)",("s2",a["reg"],"scope",a["stable"],"withdraw","complete-comparable-scope",cp2,"current","missing page"))
        ready(db,"s2")
        with self.assertRaisesRegex(sqlite3.IntegrityError,"partial evidence"):
            publish(db,"stable","s2","s1",manifest("s2"))
        self.assertEqual(db.execute("SELECT active_snapshot FROM publication_channel").fetchone()[0],"s1")
        self.assertEqual(db.execute("SELECT state FROM snapshot WHERE id='s2'").fetchone()[0],"ready")
        self.assertEqual(db.execute("SELECT sealed FROM source_checkpoint WHERE id=?",(cp2,)).fetchone()[0],0)
        self.assertEqual(db.execute("SELECT count(*) FROM publication").fetchone()[0],1)
        self.rejects("UPDATE snapshot_record SET availability='removed' WHERE snapshot_id='s1'",message="frozen")
        self.rejects("UPDATE observation SET normalized='{}' WHERE id=?",(ob,))
        self.rejects("INSERT INTO raw_document(checkpoint_id,locator,media_type,payload) VALUES(?,?,?,?)",(cp,"late","test",b"a"),"sealed")
    def test_06_dependency_structure_alias_and_separate_authorization(self):
        a,b,c=self.base();db=self.db
        cp=checkpoint(db,a,"first");doc,ob=observation(db,a,cp)
        db.execute("INSERT INTO feature VALUES(?,?,?,?)",(ob,"tools","enabled","{}"))
        db.execute("INSERT INTO component VALUES(?,?,?,?)",(ob,"core",known(db,"library"),"{}"))
        clause=(ob,0,"tools","core","any","host",known(db,"host"),known(db,"linux"),'{"operator":"platform"}',"represented")
        db.execute("INSERT INTO dependency_clause VALUES(?,?,?,?,?,?,?,?,?,?)",clause)
        member=(ob,0,0,'{"name":"fmt"}',known(db,">= 1"),known(db,"opaque"),"disabled",'["tools"]',b["reg"],b["p"],"explicit-coordinate")
        db.execute("INSERT INTO dependency_member VALUES(?,?,?,?,?,?,?,?,?,?,?)",member)
        member2=(ob,0,1,'{"name":"fmt"}',unknown(db),unknown(db),"unknown","[]",None,None,"ambiguous")
        db.execute("INSERT INTO dependency_member VALUES(?,?,?,?,?,?,?,?,?,?,?)",member2)
        self.rejects("INSERT INTO dependency_member VALUES(?,?,?,?,?,?,?,?,?,?,?)",(ob,0,2,'{}',unknown(db),unknown(db),"enabled","[]",a["reg"],b["p"],"explicit-coordinate"))
        self.rejects("INSERT INTO dependency_clause VALUES(?,?,?,?,?,?,?,?,?,?)",(ob,1,"missing",None,"all","run",unknown(db),unknown(db),None,"unknown"))
        db.execute("INSERT INTO source_alias VALUES(?,?,?,?,?)",(ob,"fmt-alias",b["p"],b["reg"],"source recipe"))
        db.execute("INSERT INTO material_authorization VALUES(?,?,?)",(ob,"denied","policy"))
        db.execute("INSERT INTO publication_channel(channel) VALUES('stable')")
        staging(db,"s1",None,[(a,cp,ob,"observed")]);ready(db,"s1")
        publish(db,"stable","s1",None,manifest("s1"))
        rows=db.execute("SELECT member_ordinal,source_target_state,role,capability FROM published_dependency_facts ORDER BY member_ordinal").fetchall()
        self.assertEqual(rows,[(0,"explicit-coordinate","host","metadata-only"),(1,"ambiguous","host","metadata-only")])
        self.assertEqual(db.execute("SELECT decision FROM material_authorization WHERE observation_id=?",(ob,)).fetchone()[0],"denied")
        self.rejects("INSERT INTO feature VALUES(?,?,?,?)",(ob,"late","enabled","{}"),"sealed")
    def test_07_search_provider_prefix_fulltext_and_keyset(self):
        a,b,c=self.base();db=self.db
        rows=[]
        for item in (a,b,c):
            cp=checkpoint(db,item,"cp");doc,ob=observation(db,item,cp,description="formatting library")
            rows.append((item,cp,ob,"observed"))
        db.execute("INSERT INTO publication_channel(channel) VALUES('stable')")
        staging(db,"s1",None,rows);ready(db,"s1");publish(db,"stable","s1",None,manifest("s1"))
        exact=db.execute("SELECT stable_id FROM search_record WHERE snapshot_id=? AND canonical_name=? ORDER BY canonical_name,stable_id,scope_key",("s1","fmt")).fetchall()
        self.assertEqual(len(exact),3); self.assertEqual(len(set(exact)),3)
        prefix=db.execute("SELECT stable_id FROM search_record WHERE snapshot_id=? AND canonical_name>=? AND canonical_name<? ORDER BY canonical_name,stable_id,scope_key",("s1","fm","fn")).fetchall()
        self.assertEqual(prefix,exact)
        fts=db.execute("SELECT s.stable_id FROM search_fts JOIN search_record s ON s.id=search_fts.rowid WHERE search_fts MATCH ? AND s.snapshot_id=? ORDER BY s.canonical_name,s.stable_id,s.scope_key",("formatting","s1")).fetchall()
        self.assertEqual(fts,exact)
        first=db.execute("SELECT canonical_name,stable_id,scope_key FROM search_record WHERE snapshot_id=? ORDER BY canonical_name,stable_id,scope_key LIMIT 2",("s1",)).fetchall()
        tail=db.execute("SELECT canonical_name,stable_id,scope_key FROM search_record WHERE snapshot_id=? AND (canonical_name,stable_id,scope_key)>(?,?,?) ORDER BY canonical_name,stable_id,scope_key LIMIT 2",("s1",*first[-1])).fetchall()
        self.assertEqual([x[1] for x in first+tail],[x[0] for x in exact])
        self.assertEqual(db.execute("SELECT count(*) FROM search_record WHERE snapshot_id=? AND registry_id=?",("s1",a["reg"])).fetchone()[0],1)
    def test_08_explicit_event_lifecycle_and_authorization_default(self):
        a,b,c=self.base();db=self.db
        cp1=checkpoint(db,a,"baseline");doc,ob=observation(db,a,cp1)
        db.execute("INSERT INTO publication_channel(channel) VALUES('stable')")
        staging(db,"s1",None,[(a,cp1,ob,"observed")]);ready(db,"s1")
        publish(db,"stable","s1",None,manifest("s1"))
        previous="s1"
        for sid,kind,availability in (("s2","withdraw","withdrawn"),("s3","restore","observed"),
                                     ("s4","remove","removed"),("s5","restore","observed")):
            cp=checkpoint(db,a,sid,"partial" if kind=="withdraw" else "complete")
            staging(db,sid,previous,[(a,cp,ob,availability)])
            self.rejects("INSERT INTO change_event VALUES(?,?,?,?,?,?,?,?,?)",
                (sid,a["reg"],"scope",a["stable"],"withdraw","observation",cp,"current","no explicit evidence"))
            db.execute("INSERT INTO change_event VALUES(?,?,?,?,?,?,?,?,?)",
                (sid,a["reg"],"scope",a["stable"],kind,"explicit-upstream",cp,"current","explicit event"))
            ready(db,sid);publish(db,"stable",sid,previous,manifest(sid))
            previous=sid
        rows=db.execute("SELECT sr.snapshot_id,sr.availability,coalesce(e.event_kind,''),a.decision "
            "FROM snapshot_record sr LEFT JOIN change_event e ON e.snapshot_id=sr.snapshot_id AND e.stable_id=sr.stable_id "
            "LEFT JOIN material_authorization a ON a.observation_id=sr.observation_id ORDER BY sr.snapshot_id").fetchall()
        self.assertEqual(rows,[("s1","observed","",None),("s2","withdrawn","withdraw",None),
            ("s3","observed","restore",None),("s4","removed","remove",None),("s5","observed","restore",None)])
        self.assertEqual(db.execute("SELECT active_snapshot FROM publication_channel").fetchone()[0],"s5")
        self.assertEqual(db.execute("SELECT count(*) FROM search_record WHERE stable_id=?",(a["stable"],)).fetchone()[0],5)
        self.assertEqual(db.execute("SELECT count(*) FROM publication").fetchone()[0],5)
        self.rejects("UPDATE publication_channel SET active_snapshot='s1' WHERE channel='stable'",message="invalid publication channel transition")
        print("TRACE explicit events withdraw→restore→remove→restore; active=s5 historical published=5, no implicit authorization")
    def test_09_connection_busy_timeout_contract(self):
        db=self.db
        self.assertEqual(db.execute("PRAGMA busy_timeout").fetchone()[0],2000)
        for bad in (True, False, -1, 60001, 1.5, "120", None):
            with self.assertRaisesRegex(ValueError,"busy_timeout_ms"):
                connect(self.path.parent/"invalid.db",busy_timeout_ms=bad)
        self.assertFalse((self.path.parent/"invalid.db").exists())
        for budget in (0,1,125,60000):
            with connect(self.path,busy_timeout_ms=budget) as configured:
                self.assertEqual(configured.execute("PRAGMA busy_timeout").fetchone()[0],budget)
                self.assertEqual(configured.execute("PRAGMA foreign_keys").fetchone()[0],1)
            configured.close()
            with connect(self.path,readonly=True,busy_timeout_ms=budget) as reader:
                self.assertEqual(reader.execute("PRAGMA busy_timeout").fetchone()[0],budget)
                self.assertEqual(reader.execute("PRAGMA query_only").fetchone()[0],1)
            reader.close()
if __name__=="__main__": unittest.main(verbosity=2)
