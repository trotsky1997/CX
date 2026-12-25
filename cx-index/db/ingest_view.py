# SPDX-License-Identifier: Apache-2.0
"""Trusted local canonical SQLite import of bounded metadata observation views."""
import argparse
import datetime
import json
from pathlib import Path
from urllib.parse import quote

import database
import dependency_projection
import lifecycle_projection


MAX_BYTES = 16 * 1024 * 1024
MAX_RECORDS = 10000


def _json(value):
    return json.dumps(value, ensure_ascii=False, sort_keys=True, separators=(",", ":"), allow_nan=False)


def _text(value, field):
    if not isinstance(value, str) or not value or "\0" in value or len(value.encode()) > 4096:
        raise ValueError(f"invalid {field}")
    return value


def _obj(value, field):
    if not isinstance(value, dict):
        raise ValueError(f"invalid {field}")
    return value


def _metadata_contract(value, field):
    """Only declared CX envelope flags; never interpret arbitrary upstream metadata."""
    value=_obj(value,field)
    for key,expected in (("consumptionAllowed",False),("resolverAuthorized",False),
                         ("materialized",False),("metadataOnly",True)):
        if key in value and value[key] is not expected:
            raise ValueError(f"contradictory metadata-only declaration: {field}.{key}")


def _timestamp():
    return datetime.datetime.now(datetime.timezone.utc).isoformat()


def _coord(db, value):
    if value is None:
        return database.coordinate(db, "unknown")
    return database.coordinate(db, "known", value if isinstance(value, str) else _json(value))


def _key(*parts):
    return ":".join(quote(str(part), safe="") for part in parts)


def read_view(path):
    path = Path(path)
    with path.open("rb") as stream:
        body = stream.read(MAX_BYTES + 1)
    if len(body) > MAX_BYTES:
        raise ValueError("view exceeds byte limit")
    # Reject ambiguous duplicate JSON fields before normalization.
    def pairs(entries):
        out = {}
        for key, value in entries:
            if key in out:
                raise ValueError("duplicate JSON field")
            out[key] = value
        return out
    return json.loads(body, object_pairs_hook=pairs)


def validate_view(view):
    """First slice: one represented source per provider/registry/scope; no
    material-bearing, withdrawn, or multi-owner records guessed into a scope."""
    view = _obj(view, "view")
    if view.get("format") != "cx-catalog-view/1":
        raise ValueError("unsupported observation view format")
    if len(_json(view).encode()) > MAX_BYTES:
        raise ValueError("view exceeds byte limit")
    manifest = _obj(view.get("manifest"), "manifest")
    _metadata_contract(view,"view")
    _metadata_contract(manifest,"manifest")
    if "coverage" in view: _metadata_contract(view["coverage"],"view coverage")
    sources = manifest.get("sources")
    records = view.get("records")
    if not isinstance(sources, list) or not sources or len(sources) > MAX_RECORDS:
        raise ValueError("invalid sources")
    if not isinstance(records, list) or len(records) > MAX_RECORDS:
        raise ValueError("invalid records")
    groups, scopes, seen = {}, set(), set()
    for source in sources:
        source = _obj(source, "source")
        sid = _text(source.get("id"), "source id")
        provider = _text(source.get("provider"), "provider")
        registry = _text(source.get("registry"), "registry")
        coverage = _obj(source.get("coverage"), "source coverage")
        _metadata_contract(source,"source")
        _metadata_contract(coverage,"source coverage")
        scope = _text(coverage.get("scope", "current-local-view"), "scope")
        token = _text(_obj(source.get("snapshot"), "source snapshot").get("id"), "source snapshot id")
        status = coverage.get("status", "unknown")
        if status not in ("complete", "partial", "blocked", "failed", "unknown"):
            raise ValueError("unsupported source coverage")
        if coverage.get("complete") is True and status != "complete":
            raise ValueError("contradictory source coverage")
        lifecycle_projection.explicit_removed(provider,coverage)
        if sid in groups or (provider,registry,scope) in scopes:
            raise ValueError("ambiguous source scope")
        scopes.add((provider,registry,scope))
        groups[sid] = (provider,registry,scope,token,coverage,[],source)
    for record in records:
        record = _obj(record, "record")
        rid = _text(record.get("id"), "stable record id")
        identity = _obj(record.get("identity"), "identity")
        pkg = _obj(record.get("package"), "package")
        owner = record.get("sourceIds")
        if rid in seen or not isinstance(owner, list) or len(owner) != 1 or owner[0] not in groups:
            raise ValueError("duplicate record or ambiguous record source")
        seen.add(rid)
        provider,registry,scope,token,coverage,rows,_ = groups[owner[0]]
        if identity.get("provider") != provider or identity.get("registry") != registry:
            raise ValueError("record/source coordinate mismatch")
        if record.get("capability") != "metadata-only":
            raise ValueError("only metadata-only observations accepted")
        for k in ("provider","registry","name","version"):
            _text(identity.get(k), k)
            if k in pkg and pkg[k] != identity[k]:
                raise ValueError("record/package coordinate mismatch")
        observed = _obj(record.get("observed", {}), "observed")
        _metadata_contract(record,"record")
        _metadata_contract(pkg,"package")
        _metadata_contract(observed,"observed")
        if record.get("availability", "observed") != "observed":
            raise ValueError("unsupported authorization/lifecycle observation")
        lifecycle_projection.native_yank_state(provider,token,coverage,record)
        if coverage.get("status") in ("failed","blocked"):
            raise ValueError("failed source must not introduce observations")
        rows.append(record)
    return groups


def _ensure(db, lookup, args, insert, values, expected=None):
    row = db.execute(lookup, args).fetchone()
    if row is None:
        return db.execute(insert, values).lastrowid
    if expected is not None and tuple(row[1:]) != tuple(expected):
        raise ValueError("contradictory existing identity")
    return row[0]


def _conda_artifact(db, record, variant_id):
    """Only exact native collector file coordinates, never a material locator."""
    identity=record["identity"]
    if identity["provider"]!="conda" or "nativeId" not in identity:
        return None
    revision=_obj(identity.get("revision"),"Conda revision")
    variant=_obj(identity.get("variant"),"Conda variant")
    filename=_text(revision.get("filename"),"Conda filename")
    subdir=_text(revision.get("subdir"),"Conda subdir")
    kind=revision.get("format")
    build=_text(revision.get("build"),"Conda build")
    number=revision.get("build_number")
    if kind not in ("conda","tar.bz2") or filename!=identity["name"]+"-"+identity["version"]+"-"+build+"."+kind:
        raise ValueError("contradictory Conda artifact filename")
    if (variant_id is None or variant.get("subdir")!=subdir or variant.get("format")!=kind
        or identity["nativeId"]!=subdir+":"+kind+":"+filename
        or record["id"]!="conda/"+identity["registry"]+"/"+identity["nativeId"]
        or record["package"].get("revision")!=revision or record["package"].get("variant")!=variant):
        raise ValueError("contradictory Conda artifact identity")
    if type(number) is not int or not 0<=number<=(1<<63)-1:
        raise ValueError("invalid Conda artifact build number")
    metadata=_obj(record["package"].get("metadata",{}),"Conda metadata")
    size=metadata.get("size")
    if size is not None and (type(size) is not int or not 0<=size<=(1<<63)-1):
        raise ValueError("invalid Conda artifact size")
    key=_coord(db,filename)
    unknown=database.coordinate(db,"unknown")
    return _ensure(db,
        "SELECT id,build_number,size_bytes FROM artifact WHERE variant_id=? AND artifact_kind=? AND artifact_key=? AND package_revision=?",
        (variant_id,kind,key,unknown),
        "INSERT INTO artifact(variant_id,artifact_kind,artifact_key,package_revision,build_number,size_bytes) VALUES(?,?,?,?,?,?)",
        (variant_id,kind,key,unknown,number,size),(number,size))


def _record_identity(db, registry_id, record):
    i = record["identity"]
    ns = _coord(db, i.get("namespace"))
    kind = _text(i.get("kind", "package"), "package kind")
    package_id = _ensure(db, "SELECT id,external_id FROM package WHERE registry_id=? AND namespace=? AND canonical_name=? AND kind=?",
        (registry_id,ns,i["name"],kind), "INSERT INTO package(registry_id,external_id,namespace,canonical_name,kind) VALUES(?,?,?,?,?)",
        (registry_id,_key("cx-package",i["provider"],i["registry"],ns,i["name"],kind),ns,i["name"],kind),
        (_key("cx-package",i["provider"],i["registry"],ns,i["name"],kind),))
    scheme = _text(i.get("versionScheme","opaque"),"version scheme")
    family = _key(i["provider"],scheme)
    version_id = _ensure(db,"SELECT id,comparison_family FROM version WHERE package_id=? AND scheme=? AND raw_version=?",
        (package_id,scheme,i["version"]),"INSERT INTO version(package_id,scheme,raw_version,comparison_family) VALUES(?,?,?,?)",
        (package_id,scheme,i["version"],family),(family,))
    revision = _coord(db,i.get("revision"))
    revision_id = _ensure(db,"SELECT id FROM revision WHERE version_id=? AND revision_kind=? AND raw_revision=?",
        (version_id,"upstream-observed",revision),"INSERT INTO revision(version_id,revision_kind,raw_revision) VALUES(?,?,?)",
        (version_id,"upstream-observed",revision))
    variant_id = None
    if i.get("variant") is not None:
        variant = _obj(i["variant"],"variant")
        exact = _coord(db,variant)
        os = _coord(db,variant.get("os"))
        arch = _coord(db,variant.get("architecture",variant.get("arch")))
        abi = _coord(db,variant.get("abi"))
        settings = _json(_obj(variant.get("settings",{}),"variant settings"))
        options = _json(_obj(variant.get("options",{}),"variant options"))
        variant_id = _ensure(db,
            "SELECT id,os,arch,abi,settings,options FROM variant WHERE revision_id=? AND variant_kind=? AND exact_variant_key=?",
            (revision_id,"upstream-observed",exact),
            "INSERT INTO variant(revision_id,variant_kind,exact_variant_key,os,arch,abi,settings,options) VALUES(?,?,?,?,?,?,?,?)",
            (revision_id,"upstream-observed",exact,os,arch,abi,settings,options),(os,arch,abi,settings,options))
    existing=db.execute("SELECT registry_id,revision_id,variant_id,artifact_id FROM record_identity WHERE stable_id=?",(record["id"],)).fetchone()
    if existing is None:
        artifact_id=_conda_artifact(db,record,variant_id)
        db.execute("INSERT INTO record_identity VALUES(?,?,?,?,?)",(record["id"],registry_id,revision_id,variant_id,artifact_id))
    elif existing[:3] != (registry_id,revision_id,variant_id):
        raise ValueError("contradictory stable record identity")
    elif existing[3] is not None and existing[3]!=_conda_artifact(db,record,variant_id):
        raise ValueError("contradictory stable artifact identity")
    # An archived identity with NULL artifact remains unchanged; the old
    # observation did not establish the normalized artifact association.


def _coverage_rows(source, normalized_current, record_count):
    """Preserve explicit source-declared dimension evidence, not inferred history."""
    current=source["coverage"]
    status=current.get("status","unknown")
    declared=source.get("coverageDimensions")
    if "coverageDimensions" not in source:
        return [("current",status,_json(normalized_current),record_count,None),
                ("history","unknown","{}",0,None),("target","unknown","{}",0,None)]
    declared=_obj(declared,"coverage dimensions")
    if set(declared)!={"current","history","target"}:
        raise ValueError("incomplete coverage dimensions")
    rows=[]
    for dimension in ("current","history","target"):
        entry=_obj(declared[dimension],"coverage dimension")
        if set(entry)!={"status","boundary","observedCount","issue"}:
            raise ValueError("invalid coverage dimension fields")
        state=entry["status"]
        boundary=_obj(entry["boundary"],"coverage dimension boundary")
        _metadata_contract(boundary,"coverage dimension boundary")
        count=entry["observedCount"]
        issue=entry["issue"]
        if state not in ("complete","partial","blocked","failed","unknown"):
            raise ValueError("unsupported coverage dimension status")
        if type(count) is not int or not 0 <= count <= (1<<63)-1:
            raise ValueError("invalid coverage dimension count")
        if issue is not None:
            _text(issue,"coverage dimension issue")
        if boundary.get("complete") is True and state!="complete":
            raise ValueError("contradictory coverage dimension boundary")
        if dimension=="current":
            if state!=status or _json(boundary)!=_json(current) or count!=record_count:
                raise ValueError("current dimension differs from input scope evidence")
            boundary=normalized_current
        rows.append((dimension,state,_json(boundary),count,issue))
    return rows


def _import_group(db, group, stamp):
    provider,registry,scope,token,coverage,records,source = group
    db.execute("INSERT INTO provider VALUES(?,?,?) ON CONFLICT(id) DO NOTHING",(provider,"local-observation","opaque/1"))
    reg = _ensure(db,"SELECT id FROM registry WHERE provider_id=? AND registry_key=?",(provider,registry),
        "INSERT INTO registry(provider_id,registry_key,origin) VALUES(?,?,?)",(provider,registry,"explicit-local-observation"))
    checkpoint_args=(reg,scope,token,"view-import/2","cx-catalog-view/1")
    prior=db.execute("SELECT id,sealed FROM source_checkpoint WHERE registry_id=? AND scope_key=? AND upstream_token=? AND collector_version=? AND source_schema=?",checkpoint_args).fetchone()
    status=coverage.get("status","unknown")
    expected={}
    projected_by_record={}
    for record in records:
        _record_identity(db,reg,record)
        normalized=dict(record)
        desc=record["package"].get("description")
        if isinstance(desc,str):
            normalized["description"]=desc
        projected=dependency_projection.project(record)
        normalized["dependencyProjection"]=dependency_projection.summary(projected)
        projected_by_record[record["id"]]=projected
        expected[record["id"]]=(_json(record).encode(),_json(normalized))
    coverage={**coverage,"dependencyProjection":{"status":"partial" if any(p["issues"] for p in projected_by_record.values()) else "represented-input-only",
        "issueCount":sum(len(p["issues"]) for p in projected_by_record.values()),"resolutionPerformed":False}}
    dimensions=_coverage_rows(source,coverage,len(records))
    if prior is not None:
        cp=prior[0]
        stored={rid:(payload,normalized) for rid,payload,normalized in db.execute(
          "SELECT o.stable_id,d.payload,o.normalized FROM observation o JOIN raw_document d ON d.id=o.document_id WHERE o.checkpoint_id=?",(cp,))}
        actual_coverage=db.execute("SELECT dimension,status,boundary,observed_count,issue FROM coverage WHERE checkpoint_id=? ORDER BY dimension",(cp,)).fetchall()
        if stored != expected or actual_coverage != dimensions:
            raise ValueError("checkpoint reuse has differing observation evidence")
        declaration=db.execute("SELECT payload FROM raw_document WHERE checkpoint_id=? AND locator='canonical-source-declaration'",(cp,)).fetchone()
        if declaration is not None and declaration[0] != _json(source).encode():
            raise ValueError("checkpoint reuse has differing source declaration")
        return reg,cp,{rid:oid for rid,oid in db.execute("SELECT stable_id,id FROM observation WHERE checkpoint_id=?",(cp,))}
    cp=db.execute("INSERT INTO source_checkpoint(registry_id,scope_key,upstream_token,collector_version,source_schema,observed_at) VALUES(?,?,?,?,?,?)",(*checkpoint_args,stamp)).lastrowid
    run=db.execute("INSERT INTO ingest_run(checkpoint_id,run_key,started_at) VALUES(?,?,?)",(cp,_key("view-import/2",provider,registry,scope,token),stamp)).lastrowid
    db.executemany("INSERT INTO coverage VALUES(?,?,?,?,?,?)",[(cp,*row) for row in dimensions])
    observations={}
    for ordinal,(rid,(raw,normalized)) in enumerate(sorted(expected.items())):
        doc=db.execute("INSERT INTO raw_document(checkpoint_id,locator,media_type,payload) VALUES(?,?,?,?)",
            (cp,_key("canonical-json-record",rid),"application/json",raw)).lastrowid
        oid=db.execute("INSERT INTO observation(checkpoint_id,registry_id,scope_key,stable_id,document_id,ordinal,normalized,observed_at) VALUES(?,?,?,?,?,?,?,?)",
            (cp,reg,scope,rid,doc,0,normalized,stamp)).lastrowid
        dependency_projection.insert(db,oid,projected_by_record[rid])
        db.execute("INSERT INTO material_authorization VALUES(?,?,?)",(oid,"denied","metadata-only observation"))
        db.execute("INSERT INTO ingest_page(run_id,ordinal,page_key,status,received_at,document_id) VALUES(?,?,?,?,?,?)",
            (run,ordinal,rid,"complete",stamp,doc))
        observations[rid]=oid
    # Retain the original source envelope for every new checkpoint.
    # A declaration is evidence, not another observation or record page.
    doc=db.execute("INSERT INTO raw_document(checkpoint_id,locator,media_type,payload) VALUES(?,?,?,?)",
        (cp,"canonical-source-declaration","application/json",_json(source).encode())).lastrowid
    if not observations:
        page_status=status if status in ("complete","failed","blocked") else "partial"
        db.execute("INSERT INTO ingest_page(run_id,ordinal,page_key,status,received_at,document_id) VALUES(?,?,?,?,?,?)",
            (run,0,"source-declaration",page_status,stamp,doc))
    # A received declaration is not independent proof of upstream completeness.
    run_state="complete" if status=="complete" else "partial"
    if status in ("blocked","failed"): run_state=status
    db.execute("UPDATE ingest_run SET finished_at=?,state=?,issue=? WHERE id=?",
        (stamp,run_state,"source failed" if run_state=="failed" else None,run))
    return reg,cp,observations


def stage_view(db, view, *, snapshot, channel, expected):
    groups=validate_view(view)
    _text(snapshot,"snapshot");_text(channel,"channel")
    if expected is not None: _text(expected,"expected snapshot")
    stamp=_timestamp()
    if db.in_transaction: raise ValueError("import must own transaction")
    db.execute("BEGIN IMMEDIATE")
    try:
        db.execute("INSERT INTO publication_channel(channel) VALUES(?) ON CONFLICT(channel) DO NOTHING",(channel,))
        if db.execute("SELECT active_snapshot FROM publication_channel WHERE channel=?",(channel,)).fetchone()[0] != expected:
            raise ValueError("publication predecessor changed")
        db.execute("INSERT INTO snapshot(id,parent_id,created_at) VALUES(?,?,?)",(snapshot,expected,stamp))
        scopes={};observed={};lifecycle={}
        for group in groups.values():
            reg,cp,rows=_import_group(db,group,stamp)
            provider,_,scope,token,coverage,source_records,_=group
            scopes[reg,scope]=cp
            present_files={lifecycle_projection.file_coordinate(record) for record in source_records}
            removed=lifecycle_projection.explicit_removed(provider,coverage)
            # Match native collection_delta: presence of the exact file
            # suppresses its simultaneous removal declaration.
            lifecycle[reg,scope]=(provider,token,coverage,{k:v for k,v in removed.items() if k not in present_files})
            for rid,oid in rows.items(): observed[reg,scope,rid]=oid
        if expected is not None:
            for reg,scope,cp in db.execute("SELECT registry_id,scope_key,checkpoint_id FROM snapshot_scope WHERE snapshot_id=?",(expected,)):
                scopes.setdefault((reg,scope),cp)
        for (reg,scope),cp in scopes.items():
            db.execute("INSERT INTO snapshot_scope VALUES(?,?,?,?)",(snapshot,reg,scope,cp))
        old={}
        if expected is not None:
            for reg,scope,rid,oid,state,capability in db.execute(
              "SELECT registry_id,scope_key,stable_id,observation_id,availability,capability FROM snapshot_record WHERE snapshot_id=?",(expected,)):
                old[reg,scope,rid]=(oid,state,capability)
        for (reg,scope,rid),oid in observed.items():
            previous=old.get((reg,scope,rid))
            provider,token,coverage,_=lifecycle[reg,scope]
            record=json.loads(db.execute("SELECT normalized FROM observation WHERE id=?",(oid,)).fetchone()[0])
            yank=lifecycle_projection.native_yank_state(provider,token,coverage,record)
            state="yanked" if yank is True else "observed"
            kind="add" if previous is None else "update" if previous[0]!=oid else None
            evidence="observation";why="explicit observed record"
            if yank is True:
                kind="yank" if previous is None or previous[1]!="yanked" else None
                evidence="explicit-upstream"
                why=lifecycle_projection.reason({"nativeId":record["identity"]["nativeId"],"sourcePath":record["observed"]["indexPath"],"yanked":True})
            elif previous is not None and previous[1]=="yanked":
                if yank is not False:
                    raise ValueError("native restoration requires explicit false yank flag")
                kind="restore";evidence="explicit-upstream"
                why=lifecycle_projection.reason({"nativeId":record["identity"]["nativeId"],"sourcePath":record["observed"]["indexPath"],"yanked":False})
            elif previous is not None and previous[1]=="removed":
                if not lifecycle_projection.observed_evidence(provider,token,coverage,record):
                    raise ValueError("restoration requires explicit same-scope Conda observation evidence")
                kind="restore"
                why=lifecycle_projection.reason({"subdir":record["identity"]["revision"]["subdir"],
                    "filename":record["identity"]["revision"]["filename"],"sourcePath":record["observed"]["sourcePath"]})
            db.execute("INSERT INTO snapshot_record VALUES(?,?,?,?,?,?,'metadata-only')",(snapshot,reg,scope,rid,oid,state))
            if kind:
                db.execute("INSERT INTO change_event VALUES(?,?,?,?,?,? ,?,'current',?)",
                    (snapshot,reg,scope,rid,kind,evidence,scopes[reg,scope],why))
        for (reg,scope,rid),(oid,state,capability) in old.items():
            if (reg,scope,rid) in observed: continue
            # Omission is not withdrawal evidence. Exact same-scope native
            # removed evidence may transition a retained record once.
            next_state="not-observed" if state=="observed" else state
            if (reg,scope) in lifecycle:
                _,_,_,removed=lifecycle[reg,scope]
                record=json.loads(db.execute("SELECT normalized FROM observation WHERE id=?",(oid,)).fetchone()[0])
                key=lifecycle_projection.file_coordinate(record)
                if key in removed and state!="removed":
                    next_state="removed"
                    db.execute("INSERT INTO change_event VALUES(?,?,?,?,?,'explicit-upstream',?,'current',?)",
                       (snapshot,reg,scope,rid,"remove",scopes[reg,scope],lifecycle_projection.reason(removed[key])))
            db.execute("INSERT INTO snapshot_record VALUES(?,?,?,?,?,?,?)",
                (snapshot,reg,scope,rid,oid,next_state,capability))
        db.execute("UPDATE snapshot SET state='ready' WHERE id=?",(snapshot,))
        db.commit()
    except BaseException:
        db.rollback()
        raise
    return snapshot


def ingest_and_publish(db, view, *, snapshot, channel="local", expected=None):
    stage_view(db,view,snapshot=snapshot,channel=channel,expected=expected)
    # The existing schema-owned publication function has its own write
    # transaction and repeats predecessor CAS; a failed publish leaves ready
    # candidate staged, never changes active or exposes through read surface.
    return database.publish(db,channel,snapshot,expected,_json({
        "format":"cx-index-local-publication/1","snapshotId":snapshot,"metadataOnly":True}))


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--database",required=True,type=Path)
    parser.add_argument("--view",required=True,type=Path)
    parser.add_argument("--snapshot",required=True)
    parser.add_argument("--channel",default="local")
    parser.add_argument("--expected")
    args=parser.parse_args()
    db=database.connect(args.database)
    try:
        database.migrate(db)
        result=ingest_and_publish(db,read_view(args.view),snapshot=args.snapshot,channel=args.channel,expected=args.expected)
        print(_json({"snapshotId":result,"metadataOnly":True,"externalPublication":False}))
    finally:
        db.close()


if __name__=="__main__":
    main()
