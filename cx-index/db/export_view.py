# SPDX-License-Identifier: Apache-2.0
"""Export a pinned published canonical SQLite snapshot as a local CX metadata view."""
import argparse
import json
from pathlib import Path
from urllib.parse import quote

import database

MAX_ROWS = 10000
MAX_BYTES = 16 * 1024 * 1024


def _json(value):
    return json.dumps(value, ensure_ascii=False, sort_keys=True, separators=(",",":"), allow_nan=False)


def _bounded_rows(db, sql, args, limit):
    rows = db.execute(sql + " LIMIT ?", (*args, limit+1)).fetchall()
    if len(rows) > limit:
        raise ValueError("snapshot exceeds export row budget")
    return rows


def export_snapshot(db, snapshot, *, source_scope=None, max_rows=MAX_ROWS, max_bytes=MAX_BYTES):
    """Own a read-only SQLite transaction; never silently select the active alias.

    The active observation view is suitable for existing publish-local. Omitted
    historical/non-observed memberships are explicit coverage details, not active
    records. No artifact authority or remote publication is exported.
    """
    if not isinstance(snapshot,str) or not snapshot or "\0" in snapshot:
        raise ValueError("explicit snapshot required")
    if source_scope is not None:
        if not isinstance(source_scope,(tuple,list)) or len(source_scope)!=3 or any(
            not isinstance(x,str) or not x or "\0" in x or len(x.encode())>4096 for x in source_scope):
            raise ValueError("invalid explicit source scope")
        source_scope=tuple(source_scope)
    if not isinstance(max_rows,int) or isinstance(max_rows,bool) or not 1 <= max_rows <= MAX_ROWS:
        raise ValueError("invalid row budget")
    if not isinstance(max_bytes,int) or isinstance(max_bytes,bool) or not 1 <= max_bytes <= MAX_BYTES:
        raise ValueError("invalid byte budget")
    if db.in_transaction or db.execute("PRAGMA query_only").fetchone() != (1,):
        raise ValueError("export requires own read-only connection")
    db.execute("BEGIN")
    try:
        if db.execute("SELECT 1 FROM publication p JOIN snapshot s ON s.id=p.snapshot_id WHERE s.state='published' AND s.id=?",(snapshot,)).fetchone() is None:
            raise ValueError("snapshot is not published")
        scope_filter=" AND r.provider_id=? AND r.registry_key=? AND ss.scope_key=?" if source_scope is not None else ""
        scope_args=(snapshot,*source_scope) if source_scope is not None else (snapshot,)
        scope_rows = _bounded_rows(db,"""SELECT ss.registry_id,ss.scope_key,ss.checkpoint_id,r.provider_id,r.registry_key,c.upstream_token
          FROM snapshot_scope ss JOIN registry r ON r.id=ss.registry_id JOIN source_checkpoint c ON c.id=ss.checkpoint_id
          WHERE ss.snapshot_id=?"""+scope_filter+" ORDER BY r.provider_id,r.registry_key,ss.scope_key",scope_args,max_rows)
        if source_scope is not None and len(scope_rows)!=1:
            raise ValueError("source scope is not represented in snapshot")
        scopes={}
        for reg,scope,cp,provider,registry,token in scope_rows:
            dimensions={dimension:{"status":status,"boundary":json.loads(boundary),"observedCount":count,"issue":issue}
              for dimension,status,boundary,count,issue in db.execute("SELECT dimension,status,boundary,observed_count,issue FROM coverage WHERE checkpoint_id=? ORDER BY dimension",(cp,))}
            if set(dimensions)!={"current","history","target"}:
                raise ValueError("incomplete published coverage dimensions")
            declaration=db.execute("SELECT payload FROM raw_document WHERE checkpoint_id=? AND locator='canonical-source-declaration'",(cp,)).fetchone()
            source_evidence=None
            if declaration is not None:
                source_evidence=json.loads(declaration[0])
                if (not isinstance(source_evidence,dict) or source_evidence.get("provider")!=provider
                    or source_evidence.get("registry")!=registry or not isinstance(source_evidence.get("id"),str)
                    or not source_evidence["id"] or not isinstance(source_evidence.get("snapshot"),dict)
                    or source_evidence["snapshot"].get("id")!=token or not isinstance(source_evidence.get("coverage"),dict)
                    or source_evidence["coverage"].get("scope","current-local-view")!=scope):
                    raise ValueError("source declaration does not match published scope")
            scopes[reg,scope] = {"provider":provider,"registry":registry,"scope":scope,
              "sourceSnapshotId":token,"coverage":dimensions,"observedRecords":0,"retainedRecords":[],
              "_checkpoint":cp,"_source_ids":set(),"_declaration":source_evidence}
        row_filter=" AND sr.registry_id=? AND sr.scope_key=?" if source_scope is not None else ""
        row_args=(snapshot,scope_rows[0][0],scope_rows[0][1]) if source_scope is not None else (snapshot,)
        rows=_bounded_rows(db,"""SELECT sr.registry_id,sr.scope_key,sr.stable_id,sr.availability,sr.capability,
          o.checkpoint_id,o.normalized,d.payload,c.collector_version,c.upstream_token
          FROM snapshot_record sr JOIN observation o ON o.id=sr.observation_id
          JOIN raw_document d ON d.id=o.document_id JOIN source_checkpoint c ON c.id=o.checkpoint_id
          WHERE sr.snapshot_id=?"""+row_filter+" ORDER BY sr.stable_id COLLATE BINARY,sr.scope_key COLLATE BINARY",row_args,max_rows)
        records=[]; seen=set(); source_ids={}
        for reg,scope,rid,availability,capability,cp,normalized,payload,collector,token in rows:
            context=scopes[reg,scope]
            if availability!="observed":
                context["retainedRecords"].append({"recordId":rid,"availability":availability,"sourceSnapshotId":token})
                continue
            if rid in seen:
                raise ValueError("duplicate active stable record across scopes")
            if capability!="metadata-only" or collector not in ("view-import/1","view-import/2") or not isinstance(payload,bytes):
                raise ValueError("unsupported active observation material or evidence shape")
            record=json.loads(payload)
            facts=json.loads(normalized)
            # Imported canonical JSON record evidence and normalized fields
            # have equal identity and exact source IDs. This is not a hash
            # or external integrity claim.
            if record.get("id")!=rid or facts.get("id")!=rid or record.get("identity")!=facts.get("identity") or record.get("sourceIds")!=facts.get("sourceIds") or record.get("capability")!="metadata-only":
                raise ValueError("contradictory stored observation")
            identity=record["identity"]
            if identity.get("provider")!=context["provider"] or identity.get("registry")!=context["registry"]:
                raise ValueError("observation scope mismatch")
            ids=record.get("sourceIds")
            if not isinstance(ids,list) or len(ids)!=1 or not isinstance(ids[0],str) or not ids[0]:
                raise ValueError("unsupported observation source identity")
            # A scope's selected source checkpoint and the observed evidence
            # must agree. Historical carried records go to coverage above.
            if cp!=context["_checkpoint"]:
                raise ValueError("active observation checkpoint differs from scope")
            sid=ids[0]
            current=context["coverage"]["current"]
            declaration=context["_declaration"]
            if declaration is not None and declaration["id"]!=sid:
                raise ValueError("record does not match source declaration")
            source={"id":sid,"provider":context["provider"],"registry":context["registry"],
                    "snapshot":declaration["snapshot"] if declaration is not None else {"id":token},"coverage":current["boundary"],
                    "coverageDimensions":context["coverage"]}
            if sid in source_ids and source_ids[sid]!=source:
                raise ValueError("conflicting source identity")
            source_ids[sid]=source
            context["_source_ids"].add(sid)
            context["observedRecords"]+=1
            seen.add(rid)
            records.append(record)
        for context in scopes.values():
            if not context["_source_ids"]:
                declaration=context["_declaration"]
                # Legacy checkpoints may not have an original declaration.
                sid=declaration["id"] if declaration is not None else "cx:coverage:"+":".join(quote(str(context[x]),safe="") for x in ("provider","registry","scope","sourceSnapshotId"))
                if sid in source_ids: raise ValueError("conflicting source identity")
                source_ids[sid]={"id":sid,
                  "provider":context["provider"],"registry":context["registry"],
                  "snapshot":declaration["snapshot"] if declaration is not None else {"id":context["sourceSnapshotId"]},
                  "coverage":context["coverage"]["current"]["boundary"],"coverageDimensions":context["coverage"]}
                if declaration is None: source_ids[sid]["sourceIdKind"]="derived-coverage-scope"
            del context["_source_ids"]
            del context["_checkpoint"]
            del context["_declaration"]
        coverage={"status":"published-observed-only","complete":False,"snapshotId":snapshot,"scopes":list(scopes.values()),
          "activeRecordCount":len(records),"retainedRecordCount":len(rows)-len(records),"historicalRecordsIncluded":False}
        if source_scope is not None:
            coverage["selection"]={"provider":source_scope[0],"registry":source_scope[1],"scope":source_scope[2]}
        view={"format":"cx-catalog-view/1","manifest":{"snapshotId":snapshot,"sources":[source_ids[k] for k in sorted(source_ids)]},
          "coverage":coverage,"records":records,"materialized":False,"consumptionAllowed":False}
        if len(_json(view).encode("utf-8"))>max_bytes:
            raise ValueError("snapshot exceeds export byte budget")
        db.rollback()
        return view
    except BaseException:
        db.rollback()
        raise


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--database",required=True,type=Path)
    parser.add_argument("--snapshot",required=True)
    parser.add_argument("--out",required=True,type=Path)
    parser.add_argument("--source-scope",nargs=3,metavar=("PROVIDER","REGISTRY","SCOPE"))
    args=parser.parse_args()
    db=database.connect(args.database,readonly=True)
    try:
        view=export_snapshot(db,args.snapshot,source_scope=args.source_scope)
    finally:
        db.close()
    # Exclusive create: never overwrite the canonical database or existing file.
    with args.out.open("x",encoding="utf-8") as stream:
        stream.write(_json(view)+"\n")


if __name__=="__main__":
    main()
