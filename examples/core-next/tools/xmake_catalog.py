#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Collect metadata-only records from a pinned local xmake-repo Git commit."""
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
from urllib.parse import urlsplit

sys.path.insert(0, str(Path(__file__).resolve().parent))
import upstream_catalog as catalog
import vcpkg_catalog as vcpkg

Error = catalog.CatalogError
OID = re.compile(r"[0-9a-f]{40}\Z")
PKG = re.compile(r"[A-Za-z0-9][A-Za-z0-9_.+-]*\Z")
VERSION = re.compile(r"add_versions\s*\(\s*([\"'])([^\"'\r\n]+)\1")
DEFAULTS = {"maxTreeBytes": 32*1024*1024, "maxBlobBytes": 4*1024*1024,
            "maxTotalBlobBytes": 128*1024*1024, "maxOutputBytes": 128*1024*1024,
            "maxRecordBytes": 1024*1024, "maxEntries": 200000, "maxPackages": 20000}


class GitSnapshot:
    """Bounded read-only commit/tree/blob access; no checkout or recipe execution."""
    def __init__(self, repo, revision, git, bounds):
        if not OID.fullmatch(revision):
            raise Error("arguments", "--revision must be a full 40-character commit ID")
        self.command = [str(git), "--no-pager", "--no-replace-objects", "-C", str(repo)]
        self.env = {k:v for k,v in os.environ.items() if not k.startswith("GIT_")}
        self.env.update(GIT_NO_LAZY_FETCH="1", GIT_NO_REPLACE_OBJECTS="1", GIT_TERMINAL_PROMPT="0",
                        GIT_OPTIONAL_LOCKS="0", GIT_ALLOW_PROTOCOL="")
        self.bounds, self.total = bounds, 0
        self.commit = self.run(["rev-parse", "--verify", revision+"^{commit}"], 128).decode().strip()
        if self.commit != revision: raise Error("snapshot", "revision is not the requested commit")
        self.tree = self.run(["rev-parse", revision+"^{tree}"], 128).decode().strip()
        listing = self.run(["ls-tree", "-r", "-t", "-z", "--full-tree", revision, "--", "packages"], bounds["maxTreeBytes"])
        self.entries = {}
        for row in listing.split(b"\0"):
            if not row: continue
            try:
                meta, rawpath = row.split(b"\t", 1); mode, kind, oid = meta.decode("ascii").split(); path = rawpath.decode("utf-8", "strict")
            except (ValueError, UnicodeError): raise Error("snapshot", "invalid Git tree entry")
            if path.startswith("/") or any(x in ("", ".", "..") for x in path.split("/")) or not OID.fullmatch(oid) or path in self.entries:
                raise Error("snapshot", "invalid or duplicate Git tree entry")
            self.entries[path]=(mode, kind, oid)
            if len(self.entries)>bounds["maxEntries"]: raise Error("bounds", "Git entry count exceeded")
        self.err=tempfile.TemporaryFile()
        self.batch=subprocess.Popen(self.command+["cat-file", "--batch"], env=self.env, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=self.err)

    def run(self, args, limit):
        with tempfile.TemporaryFile() as err:
            p=subprocess.Popen(self.command+args, env=self.env, stdout=subprocess.PIPE, stderr=err)
            try:
                data=p.stdout.read(limit+1)
                if len(data)>limit: raise Error("bounds", "Git output exceeded configured byte limit")
                if p.wait():
                    err.seek(0); raise Error("git", err.read(2048).decode("utf-8", "replace").strip())
                return data
            finally:
                p.stdout.close()
                if p.poll() is None: p.kill(); p.wait()

    def blob(self, path):
        mode,kind,oid=self.entries[path]
        if mode not in ("100644","100755") or kind!="blob": raise Error("metadata", f"{path}: expected regular Git blob")
        self.batch.stdin.write((oid+"\n").encode()); self.batch.stdin.flush()
        try: actual,kind,size=self.batch.stdout.readline(160).decode("ascii").strip().split(); size=int(size)
        except (ValueError, UnicodeError): raise Error("git", f"{path}: malformed Git blob response")
        if actual!=oid or kind!="blob" or size<0: raise Error("git", f"{path}: wrong Git object response")
        if size>self.bounds["maxBlobBytes"] or self.total+size>self.bounds["maxTotalBlobBytes"]: raise Error("bounds", f"{path}: blob budget exceeded")
        raw=self.batch.stdout.read(size)
        if len(raw)!=size or self.batch.stdout.read(1)!=b"\n": raise Error("git", f"{path}: truncated blob")
        self.total+=size
        if hashlib.sha1(b"blob "+str(size).encode()+b"\0"+raw).hexdigest()!=oid: raise Error("integrity", f"{path}: Git blob identity mismatch")
        return raw,{"path":path,"gitBlob":oid,"sha256":hashlib.sha256(raw).hexdigest(),"bytes":size}

    def close(self):
        self.batch.stdin.close(); self.batch.stdout.close()
        if self.batch.poll() is None: self.batch.terminate()
        self.batch.wait(); self.err.close()


def collect(repo, revision, output, *, git="git", url="https://github.com/xmake-io/xmake-repo", registry="xmake", bounds=None, require_complete_current=False):
    bounds=dict(DEFAULTS, **(bounds or {}))
    if set(bounds)-set(DEFAULTS) or any(not vcpkg.nonnegative(x) or x==0 or x>DEFAULTS[k] for k,x in bounds.items()): raise Error("arguments", "bounds must be positive integers no greater than defaults")
    try: parsed=urlsplit(url); parsed.port
    except ValueError: raise Error("arguments", "invalid repository URL")
    if parsed.scheme!="https" or not parsed.hostname or parsed.username or parsed.password or parsed.query or parsed.fragment: raise Error("arguments", "--url must be credential-free HTTPS")
    source_id="xmake-current" if registry=="xmake" else "xmake-"+registry+"-current"
    reader=GitSnapshot(repo,revision,git,bounds); records=[]; inputs=[]; failures=[]
    try:
        paths=sorted(p for p,(m,k,o) in reader.entries.items() if k=="blob" and re.fullmatch(r"packages/[^/]+/[^/]+/xmake\.lua",p))
        if not paths or len(paths)>bounds["maxPackages"]: raise Error("bounds", "empty package set or package count exceeded")
        for path in paths:
            name=path.split("/")[2]
            try:
                if not PKG.fullmatch(name): raise Error("metadata", "invalid package directory name")
                raw,meta=reader.blob(path); inputs.append(meta)
                recipe=raw.decode("utf-8","strict")
                versions=[]
                for match in VERSION.finditer(recipe):
                    value=match.group(2)
                    if value not in versions: versions.append(value)
                dynamic=bool(re.search(r"\badd_versions\s*\(",recipe) and not versions) or "${" in recipe
                version_status="partial" if dynamic or not versions else "literal-observations"
                version=versions[0] if versions else "unknown"
                row={"format":catalog.RECORD_FORMAT,"registry":registry,"provider":"xmake","name":name,"version":version,
                     "locator":f"{registry}:{name}@{version}","provenance":{"transport":"git","format":"xmake","git":url,"commit":reader.commit,"path":path},
                     "dependencies":[],"source":None,"yanked":False,"dependenciesResolved":False,"revision":{},"releases":[],
                     "recipeWarning":"Raw xmake.lua retained as metadata only; Lua and dependency/condition expressions were not evaluated.",
                     "xmake":{"rawRecipe":recipe,"metadata":meta,"literalVersions":versions,"versionExtraction":version_status,
                              "historyCollected":False,"dependencyExpressions":"uninterpreted raw recipe","targetsEvaluated":False}}
                catalog.validate_package_record(row,catalog.SchemaRegistry(),path,expected_provider="xmake",expected_registry=registry)
                downstream={"format":catalog.RECORD_FORMAT,"id":catalog.compute_identity_id(catalog.extract_identity(row)),"sourceIds":[source_id],
                            "identity":catalog.extract_identity(row),"capability":"metadata-only","recordSha256":hashlib.sha256(catalog.canonical_json_bytes(row)).hexdigest(),"package":row}
                if len(catalog.canonical_json_bytes(downstream))+1>bounds["maxRecordBytes"]: raise Error("bounds", "normalized record byte budget exceeded")
                records.append(row)
            except (Error,UnicodeError) as exc:
                if isinstance(exc,Error) and exc.code in ("bounds","git","integrity"): raise
                failures.append({"scope":"current","path":path,"code":getattr(exc,"code","metadata"),"message":str(exc)[:1500]})
        complete=len(records)==len(paths)
        if require_complete_current and not complete: raise Error("coverage", f"current package directory incomplete: {len(records)}/{len(paths)}")
        if not records: raise Error("coverage", "no package metadata collected")
        coverage={"status":"partial","scope":"current","currentCatalog":complete,"historicalVersions":False,"targets":[],"truncated":False,
                  "expectedRecords":len(records),"expectedPackages":len(records),"actualScope":"current package directories containing packages/<prefix>/<name>/xmake.lua",
                  "gaps":["Version extraction is partial where Lua is dynamic; literal observations are not a complete release list.","History was not collected.","Dependencies and conditions remain uninterpreted; targets were not evaluated.","All records are metadata-only."],"errors":[f["path"]+": "+f["message"] for f in failures]}
        ingest={"format":"cx-upstream-ingest/1","schema":1,"compression":"gzip","sources":[{"id":source_id,"provider":"xmake","registry":registry,
                "snapshot":{"transport":"git","commit":reader.commit,"url":url,"adapterVersion":"cx-xmake-collector/1"},"coverage":coverage,"files":["records.jsonl"]}]}
        schemas=catalog.SchemaRegistry(); schemas.validate(schemas.ingest,ingest,"collector ingest")
        payload={"records.jsonl":b"".join(catalog.canonical_json_bytes(x)+b"\n" for x in records),"history.jsonl":b"",
                 "ingest.json":catalog.pretty_json_bytes(ingest)}
        report={"format":"cx-xmake-collection/1","schema":1,"revision":reader.commit,"rootTree":reader.tree,"url":url,"registry":registry,"bounds":bounds,
                "coverage":coverage,"counts":{"recipeEntries":len(paths),"records":len(records),"literalVersionObservations":sum(len(x["xmake"]["literalVersions"]) for x in records),
                "partialVersionRecords":sum(x["xmake"]["versionExtraction"]=="partial" for x in records),"historyRecords":0,"failures":len(failures),"readBlobBytes":reader.total},
                "failures":failures,"inputs":sorted(inputs,key=lambda x:x["path"])}
        report["collectionId"]=hashlib.sha256(catalog.canonical_json_bytes(report)).hexdigest(); payload["collection.json"]=catalog.pretty_json_bytes(report)
        if sum(map(len,payload.values()))>bounds["maxOutputBytes"]: raise Error("bounds","collection output byte budget exceeded")
    finally: reader.close()
    output=Path(output).absolute(); output.parent.mkdir(parents=True,exist_ok=True); catalog.ensure_not_link(output,"collection output")
    if output.exists():
        if not output.is_dir() or {p.name for p in output.iterdir()}!=set(payload) or any(catalog.read_regular_file_bounded(output/k,len(v),k)!=v for k,v in payload.items()): raise Error("immutable","existing output differs")
        changed=False
    else:
        stage=Path(tempfile.mkdtemp(prefix="."+output.name+".staging-",dir=output.parent))
        try:
            for key,data in payload.items(): catalog._write_file_durable(stage/key,data)
            catalog._rename_snapshot_exclusive(stage,output); catalog._fsync_dir_best_effort(output.parent)
        finally:
            if stage.exists(): shutil.rmtree(stage)
        changed=True
    return {"format":"cx-xmake-collect-result/1","ok":True,"changed":changed,"collectionId":report["collectionId"],"out":str(output),"counts":report["counts"],"coverage":coverage}


def main(argv=None):
    p=argparse.ArgumentParser(description=__doc__); p.add_argument("--repo",required=True,type=Path); p.add_argument("--revision",required=True,help="full immutable 40-hex commit ID"); p.add_argument("--url",default="https://github.com/xmake-io/xmake-repo"); p.add_argument("--out",required=True,type=Path); p.add_argument("--registry",default="xmake"); p.add_argument("--git",default="git"); p.add_argument("--require-complete-current",action="store_true")
    for key,value in DEFAULTS.items(): p.add_argument("--"+re.sub(r"([A-Z])",lambda m:"-"+m[0].lower(),key),type=int,default=value,dest=key)
    a=p.parse_args(argv)
    try:
        result=collect(a.repo,a.revision,a.out,git=a.git,url=a.url,registry=a.registry,require_complete_current=a.require_complete_current,bounds={k:getattr(a,k) for k in DEFAULTS}); print(json.dumps(result,ensure_ascii=True,indent=2)); return 0
    except (Error,OSError,UnicodeError) as exc:
        print(json.dumps({"format":"cx-xmake-collect-error/1","ok":False,"error":{"code":getattr(exc,"code","io"),"message":str(exc)}},ensure_ascii=True)); return 1

if __name__=="__main__": raise SystemExit(main())
