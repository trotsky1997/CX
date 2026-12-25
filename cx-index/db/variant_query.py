# SPDX-License-Identifier: Apache-2.0
"""Trusted local, explicitly pinned canonical variant ABI assertion query."""
import json

import database

MAX_LIMIT=100

def _text(value, *, empty=False):
    return isinstance(value,str) and (empty or bool(value)) and "\0" not in value and len(value.encode())<=4096

def variant_abi_page(db, snapshot, state, value=None, *, limit=25, cursor=None):
    if not _text(snapshot) or type(limit) is not int or not 1<=limit<=MAX_LIMIT:
        raise ValueError("invalid variant query")
    if state=="known":
        if not _text(value,empty=True): raise ValueError("invalid ABI value")
    elif state not in ("unknown","not-applicable") or value is not None:
        raise ValueError("invalid ABI state")
    if db.in_transaction or db.execute("PRAGMA query_only").fetchone()!=(1,):
        raise ValueError("variant query requires own read-only connection")
    encoded=database.coordinate(db,state,value)
    context={"snapshotId":snapshot,"abi":json.loads(encoded),"limit":limit}
    after=None
    if cursor is not None:
        if (not isinstance(cursor,dict) or set(cursor)!={*context,"after"}
            or any(cursor[k]!=v or type(cursor[k]) is not type(v) for k,v in context.items())
            or not isinstance(cursor["after"],list) or len(cursor["after"])!=2
            or not all(_text(x) for x in cursor["after"])):
            raise ValueError("variant cursor query mismatch")
        after=cursor["after"]
    db.execute("BEGIN")
    try:
        if db.execute("""SELECT 1 FROM publication p JOIN snapshot s ON s.id=p.snapshot_id
            WHERE s.id=? AND s.state='published'""",(snapshot,)).fetchone() is None:
            raise ValueError("snapshot is not published")
        sql="""FROM variant va JOIN record_identity ri ON ri.variant_id=va.id
            JOIN snapshot_record sr ON sr.stable_id=ri.stable_id
            JOIN registry r ON r.id=sr.registry_id JOIN observation o ON o.id=sr.observation_id
            JOIN source_checkpoint c ON c.id=o.checkpoint_id
            JOIN revision rv ON rv.id=ri.revision_id JOIN version v ON v.id=rv.version_id
            JOIN package p ON p.id=v.package_id
            WHERE sr.snapshot_id=? AND sr.availability='observed' AND sr.capability='metadata-only'
              AND va.abi=? COLLATE BINARY"""
        args=(snapshot,encoded)
        if after is not None:
            if db.execute("SELECT 1 "+sql+" AND sr.stable_id=? AND sr.scope_key=?",(*args,*after)).fetchone() is None:
                raise ValueError("variant cursor position not observed")
            sql+=" AND (sr.stable_id COLLATE BINARY,sr.scope_key COLLATE BINARY)>(?,?)"
            args=(*args,*after)
        rows=db.execute("""SELECT sr.stable_id,sr.scope_key,r.provider_id,r.registry_key,p.canonical_name,
            v.raw_version,c.upstream_token,va.variant_kind,va.exact_variant_key,va.abi,va.os,va.arch """+sql+
            " ORDER BY sr.stable_id COLLATE BINARY,sr.scope_key COLLATE BINARY LIMIT ?",(*args,limit+1)).fetchall()
        selected=rows[:limit]
        items=[{"recordId":rid,"scope":scope,"provider":provider,"registry":registry,
                "package":name,"version":version,"sourceSnapshotId":token,
                "variantKind":kind,"variantKey":json.loads(key),"abi":json.loads(abi),
                "os":json.loads(os),"architecture":json.loads(arch)}
               for rid,scope,provider,registry,name,version,token,kind,key,abi,os,arch in selected]
        next_cursor=None
        if len(rows)>limit:
            next_cursor={**context,"after":[selected[-1][0],selected[-1][1]]}
        return {**context,"items":items,"nextCursor":next_cursor,
                "coverage":{"status":"represented-variant-assertions-only","complete":False},
                "consumptionAllowed":False,"compatibilityEvaluated":False}
    finally:
        db.rollback()
