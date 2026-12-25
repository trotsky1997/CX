# SPDX-License-Identifier: Apache-2.0
"""Trusted local canonical SQLite query of exact source feature assertions."""
import json

MAX_LIMIT=100

def _text(value):
    return isinstance(value,str) and bool(value) and "\0" not in value and len(value.encode())<=4096

def feature_page(db, snapshot, feature, *, limit=25, cursor=None):
    if not _text(snapshot) or not _text(feature) or type(limit) is not int or not 1<=limit<=MAX_LIMIT:
        raise ValueError("invalid feature query")
    if db.in_transaction or db.execute("PRAGMA query_only").fetchone()!=(1,):
        raise ValueError("feature query requires own read-only connection")
    after=None
    if cursor is not None:
        context={"snapshotId":snapshot,"feature":feature,"limit":limit}
        if (not isinstance(cursor,dict) or set(cursor)!={*context,"after"}
            or any(cursor[k]!=v or type(cursor[k]) is not type(v) for k,v in context.items())
            or not isinstance(cursor["after"],list) or len(cursor["after"])!=2
            or not all(_text(x) for x in cursor["after"])):
            raise ValueError("feature cursor query mismatch")
        after=cursor["after"]
    db.execute("BEGIN")
    try:
        if db.execute("""SELECT 1 FROM publication p JOIN snapshot s ON s.id=p.snapshot_id
            WHERE s.id=? AND s.state='published'""",(snapshot,)).fetchone() is None:
            raise ValueError("snapshot is not published")
        sql="""FROM snapshot_record sr JOIN feature f ON f.observation_id=sr.observation_id
            JOIN registry r ON r.id=sr.registry_id JOIN observation o ON o.id=sr.observation_id
            JOIN source_checkpoint c ON c.id=o.checkpoint_id
            JOIN record_identity ri ON ri.stable_id=sr.stable_id
            JOIN revision rv ON rv.id=ri.revision_id JOIN version v ON v.id=rv.version_id
            JOIN package p ON p.id=v.package_id
            WHERE sr.snapshot_id=? AND sr.availability='observed' AND sr.capability='metadata-only'
              AND f.name=? COLLATE BINARY"""
        args=(snapshot,feature)
        if after is not None:
            if db.execute("SELECT 1 "+sql+" AND sr.stable_id=? AND sr.scope_key=?",(*args,*after)).fetchone() is None:
                raise ValueError("feature cursor position not observed")
            sql+=" AND (sr.stable_id COLLATE BINARY,sr.scope_key COLLATE BINARY)>(?,?)"
            args=(*args,*after)
        rows=db.execute("""SELECT sr.stable_id,sr.scope_key,r.provider_id,r.registry_key,p.canonical_name,
            v.raw_version,c.upstream_token,f.default_state,f.raw """+sql+
            " ORDER BY sr.stable_id COLLATE BINARY,sr.scope_key COLLATE BINARY LIMIT ?",(*args,limit+1)).fetchall()
        selected=rows[:limit]
        items=[{"recordId":rid,"scope":scope,"provider":provider,"registry":registry,
                "package":name,"version":version,"sourceSnapshotId":token,
                "feature":feature,"defaultState":state,"raw":json.loads(raw)}
               for rid,scope,provider,registry,name,version,token,state,raw in selected]
        next_cursor=None
        if len(rows)>limit:
            next_cursor={"snapshotId":snapshot,"feature":feature,"limit":limit,
                         "after":[selected[-1][0],selected[-1][1]]}
        return {"snapshotId":snapshot,"feature":feature,"items":items,"nextCursor":next_cursor,
                "coverage":{"status":"represented-feature-assertions-only","complete":False},
                "consumptionAllowed":False}
    finally:
        db.rollback()
