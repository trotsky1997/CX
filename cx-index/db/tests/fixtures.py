# SPDX-License-Identifier: Apache-2.0
"""Small source-qualified deterministic SQL fixtures, using the real migrations."""
import json
from database import coordinate
STAMP="2026-12-25T01:00:00Z"
def known(db,v): return coordinate(db,"known",v)
def unknown(db): return coordinate(db,"unknown")
def na(db): return coordinate(db,"not-applicable")
def insert(db, sql, values):
    return db.execute(sql,values).lastrowid
def identity(db, provider, registry, external, *, name="fmt", scheme="opaque", revision="0", variant="x64-linux", abi="glibc"):
    db.execute("INSERT INTO provider VALUES(?,?,?) ON CONFLICT(id) DO NOTHING",(provider,"source-qualified","1"))
    db.execute("INSERT INTO registry(provider_id,registry_key,origin) VALUES(?,?,?) ON CONFLICT(provider_id,registry_key) DO NOTHING",(provider,registry,"fixture-local"))
    reg=db.execute("SELECT id FROM registry WHERE provider_id=? AND registry_key=?",(provider,registry)).fetchone()[0]
    p=insert(db,"INSERT INTO package(registry_id,external_id,namespace,canonical_name,kind) VALUES(?,?,?,?,?)",
             (reg,external,na(db),name,"library"))
    v=insert(db,"INSERT INTO version(package_id,scheme,raw_version,comparison_family) VALUES(?,?,?,?)",(p,scheme,"1.2.3",scheme))
    revision_kind={"vcpkg":"port-version","conan":"recipe-revision","conda":"build-revision"}[provider]
    provider_order=int(revision) if provider=="vcpkg" and revision.isdecimal() else None
    r=insert(db,"INSERT INTO revision(version_id,revision_kind,raw_revision,provider_order) VALUES(?,?,?,?)",(v,revision_kind,known(db,revision),provider_order))
    var=insert(db,"INSERT INTO variant(revision_id,variant_kind,exact_variant_key,os,arch,abi) VALUES(?,?,?,?,?,?)",
               (r,{"vcpkg":"triplet","conan":"package-id","conda":"subdir"}[provider],
                known(db,variant),known(db,"linux"),known(db,"x64"),known(db,abi)))
    art=insert(db,"INSERT INTO artifact(variant_id,artifact_kind,artifact_key,package_revision,build_number) VALUES(?,?,?,?,?)",
               (var,"source",known(db,"tar"),known(db,"prev-a") if provider=="conan" else na(db),
                0 if provider=="conda" else None))
    stable=external+":1"
    db.execute("INSERT INTO record_identity VALUES(?,?,?,?,?)",(stable,reg,r,var,art))
    return dict(reg=reg,p=p,v=v,r=r,var=var,art=art,stable=stable)
def checkpoint(db,item,token,status="complete",scope="scope"):
    cp=insert(db,"INSERT INTO source_checkpoint(registry_id,scope_key,upstream_token,collector_version,source_schema,observed_at) VALUES(?,?,?,?,?,?)",
              (item["reg"],scope,token,"1","fixture",STAMP))
    for dimension in ("current","history","target"):
        db.execute("INSERT INTO coverage VALUES(?,?,?,?,?,?)",(cp,dimension,status if dimension=="current" else "unknown","{}",int(status=="complete"),None))
    return cp
def observation(db,item,cp,scope="scope",description="formatting library"):
    doc=insert(db,"INSERT INTO raw_document(checkpoint_id,locator,media_type,payload) VALUES(?,?,?,?)",(cp,"manifest/"+item["stable"],"application/json",b'{}'))
    obs=insert(db,"INSERT INTO observation(checkpoint_id,registry_id,scope_key,stable_id,document_id,ordinal,normalized,observed_at) VALUES(?,?,?,?,?,?,?,?)",
               (cp,item["reg"],scope,item["stable"],doc,0,json.dumps({"description":description}),STAMP))
    return doc,obs
def staging(db,sid,parent,rows):
    db.execute("INSERT INTO snapshot(id,parent_id,created_at) VALUES(?,?,?)",(sid,parent,STAMP))
    for item,cp,obs,availability in rows:
        db.execute("INSERT OR IGNORE INTO snapshot_scope VALUES(?,?,?,?)",(sid,item["reg"],"scope",cp))
        db.execute("INSERT INTO snapshot_record(snapshot_id,registry_id,scope_key,stable_id,observation_id,availability) VALUES(?,?,?,?,?,?)",
                   (sid,item["reg"],"scope",item["stable"],obs,availability))
def ready(db,sid):
    db.execute("UPDATE snapshot SET state='ready' WHERE id=?",(sid,))
def manifest(sid):
    return json.dumps({"snapshotId":sid,"format":"cx-catalog-publication/1","shards":[{"path":"metadata/part-0.json.gz"}]})
