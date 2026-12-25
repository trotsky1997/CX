#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Real local collector + canonical SQLite export using externally supplied pinned
official public vcpkg port metadata only. No network or package material here."""
import argparse
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

REVISION="0cd8f102740ded67d1f23db399054666f3b95c90"
ORIGIN="https://github.com/microsoft/vcpkg"
RAW="https://raw.githubusercontent.com/microsoft/vcpkg/"+REVISION+"/"
LICENSE=ORIGIN+"/blob/"+REVISION+"/LICENSE.txt"

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx",required=True,type=Path)
    parser.add_argument("--db-tools",required=True,type=Path)
    parser.add_argument("--metadata-root",required=True,type=Path)
    args=parser.parse_args()
    sys.path.insert(0,str(args.db_tools.resolve()))
    import collect_view,database,export_view,ingest_view
    cx=args.cx.resolve()
    with tempfile.TemporaryDirectory(prefix="cx-vcpkg-public-") as directory:
        root=Path(directory);views={}
        for name in ("fmt","zlib"):
            logical=f"ports/{name}/vcpkg.json"
            original=args.metadata_root/logical
            manifest=json.loads(original.read_text())
            assert manifest["name"]==name
            owned=root/name/logical
            owned.parent.mkdir(parents=True)
            shutil.copyfile(original,owned)
            cmd=[str(cx),"registry", "catalog","collect","--provider","vcpkg","--registry","official-vcpkg",
                 "--snapshot",REVISION,"--from",str(root/name),"--json"]
            result=subprocess.run(cmd,cwd=root,text=True,capture_output=True,timeout=30)
            assert result.returncode==0,(cmd,result.stdout,result.stderr)
            report=json.loads(result.stdout)
            assert report["coverage"]["inputScopeOnly"] is True,report
            (row,)=report["records"]
            expected_version=next(manifest[k] for k in ("version","version-semver","version-string","version-date") if k in manifest)
            assert row["identity"]["name"]==name and row["identity"]["version"]==expected_version,row
            assert row["observed"]["sourcePath"]==logical and row["observed"]["resolverAuthorized"] is False,row
            views[name]=collect_view.adapt_collection(report,scope=logical,revision=REVISION,
              documents={logical:RAW+logical},origin=ORIGIN,license_url=LICENSE)
            print(f"actual collected {name} {expected_version} {row['id']} inputScopeOnly; "
                  f"dependencies={json.dumps(row['package']['dependencies'],sort_keys=True)}",flush=True)
        path=root/"canonical.sqlite"
        writer=database.connect(path);database.migrate(writer)
        ingest_view.ingest_and_publish(writer,collect_view.merge_scopes(list(views.values()),snapshot="S1"),snapshot="S1")
        ingest_view.ingest_and_publish(writer,collect_view.merge_scopes([views["fmt"]],snapshot="S2"),snapshot="S2",expected="S1")
        writer.close()
        reader=database.connect(path,readonly=True)
        first=export_view.export_snapshot(reader,"S1")
        second=export_view.export_snapshot(reader,"S2")
        assert first["records"]==sorted([v["records"][0] for v in views.values()],key=lambda r:r["id"]),first
        assert second["records"]==views["fmt"]["records"],second
        assert second["coverage"]["retainedRecordCount"]==1 and not second["coverage"]["complete"],second
        history=next(s for s in second["coverage"]["scopes"] if "zlib" in s["scope"])
        assert history["retainedRecords"][0]["availability"]=="not-observed",history
        assert history["sourceSnapshotId"]==REVISION and history["coverage"]["current"]["status"]=="partial",history
        assert reader.execute("SELECT count(*) FROM change_event WHERE event_kind IN ('remove','withdraw','yank')").fetchone()[0]==0
        assert reader.execute("SELECT count(*) FROM material_authorization WHERE decision='denied'").fetchone()[0]==2
        assert reader.execute("SELECT count(*) FROM source_checkpoint WHERE sealed=1").fetchone()[0]==2
        reader.close()
        publication=root/"publication"
        for view,snapshot in ((first,"S1"),(second,"S2")):
            file=root/f"{snapshot}.json";file.write_text(json.dumps(view))
            cmd=[str(cx),"registry", "catalog","publish-local","--catalog",str(file),"--snapshot",snapshot,"--out",str(publication),"--json"]
            proc=subprocess.run(cmd,cwd=root,text=True,capture_output=True,timeout=30)
            assert proc.returncode==0,(cmd,proc.stdout,proc.stderr)
            assert json.loads(proc.stdout)["written"]
            cmd=[str(cx),"registry", "catalog","search","--catalog",str(publication),"--snapshot",snapshot,"--include-package","--json"]
            proc=subprocess.run(cmd,cwd=root,text=True,capture_output=True,timeout=30)
            assert proc.returncode==0,(cmd,proc.stdout,proc.stderr)
            out=json.loads(proc.stdout)
            assert [row["id"] for row in out["records"]]==[row["id"] for row in view["records"]],out
            assert not out["consumptionAllowed"],out
        print("actual official scoped vcpkg metadata collector -> canonical SQLite two snapshots -> local publisher: fmt/zlib retained history, no inferred withdrawal or material authorization",flush=True)

if __name__=="__main__": main()
