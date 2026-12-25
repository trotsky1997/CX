#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual canonical SQLite read export through existing native gzip publisher.
Optional --require-offline-index requires a fresh CX with the nested identity fix."""
import argparse
import json
from pathlib import Path
import subprocess
import sys
import tempfile

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx",required=True,type=Path)
    parser.add_argument("--db-tools",required=True,type=Path)
    parser.add_argument("--fixture",required=True,type=Path)
    parser.add_argument("--require-offline-index",action="store_true")
    args=parser.parse_args()
    sys.path.insert(0,str(args.db_tools.resolve()))
    import database
    import export_view
    import ingest_view
    cx=args.cx.resolve()
    fixture=json.loads(args.fixture.read_text())
    with tempfile.TemporaryDirectory(prefix="cx-index-export-") as temp:
        root=Path(temp);path=root/"index.sqlite";publication=root/"publication"
        writer=database.connect(path);database.migrate(writer)
        ingest_view.ingest_and_publish(writer,fixture["snapshots"]["S1"],snapshot="S1")
        ingest_view.ingest_and_publish(writer,fixture["snapshots"]["S2"],snapshot="S2",expected="S1")
        writer.close()
        def call(*argv):
            cmd=[str(cx),"registry", "catalog",*map(str,argv),"--json"]
            proc=subprocess.run(cmd,cwd=root,text=True,capture_output=True,timeout=30)
            assert proc.returncode==0,(cmd,proc.stdout,proc.stderr)
            return json.loads(proc.stdout)
        request=root/"gzip.json";request.write_text('{"compression":"gzip"}')
        for snapshot in ("S1","S2"):
            reader=database.connect(path,readonly=True)
            view=export_view.export_snapshot(reader,snapshot)
            reader.close()
            source=root/f"{snapshot}.json";source.write_text(json.dumps(view))
            result=call("publish-local","--catalog",source,"--snapshot",snapshot,"--out",publication,"--request",request)
            assert result["written"] and not result["consumptionAllowed"],result
        for snapshot in ("S1","S2"):
            info=call("publication-info","--catalog",publication,"--snapshot",snapshot)
            assert info["selected"]["snapshotId"]==snapshot,info
            native_path=publication/info["selected"]["path"]
            manifest=json.loads((native_path/"catalog.json").read_text())
            assert manifest["snapshotId"]==snapshot and manifest["format"]=="cx-catalog-observation-shards/1",manifest
            assert manifest["shards"] and all(s["compression"]=="gzip" and (native_path/s["path"]).is_file() for s in manifest["shards"]),manifest
            expected=fixture["expected"][snapshot]["first"]+fixture["expected"][snapshot]["remaining"]
            result=call("search","fmt","--catalog",publication,"--snapshot",snapshot,"--include-package")
            assert [r["id"] for r in result["records"]]==expected,result
            assert result["sources"][0]["snapshotId"]==snapshot,result
            assert not result["consumptionAllowed"],result
            shown=call("show","fmt","--provider","fixture-c","--catalog",publication,"--snapshot",snapshot,"--include-package")
            (row,)=shown["records"]
            facts=fixture["expected"][snapshot]["C"]
            assert (row["id"],row["identity"]["revision"],row["identity"]["variant"]["abi"])==(facts["id"],facts["revision"],facts["abi"]),row
            assert row["package"]["source"]["revision"]==facts["revision"] and row["capability"]=="metadata-only",row
            exported_coverage=manifest["coverage"]["inputs"][0]
            assert exported_coverage["activeRecordCount"]==len(expected) and exported_coverage["retainedRecordCount"]==(1 if snapshot=="S2" else 0),exported_coverage
            if args.require_offline_index:
                dest=root/f"{snapshot}.sqlite"
                call("index","--catalog",native_path,"--database",dest)
                queried=call("query-index","--database",dest,"--provider","fixture-c","--name","fmt","--include-package")
                assert queried["records"]==shown["records"],queried
                assert queried["sources"][0]["snapshotId"]==snapshot,queried
        print("actual canonical S1/S2 SQLite exports through existing gzip local publisher: observed identities/source/ABI and retained coverage; "+("fresh SQLite index parity" if args.require_offline_index else "offline filtered index parity not exercised"),flush=True)

if __name__=="__main__": main()
