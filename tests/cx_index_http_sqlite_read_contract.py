#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Real SQLite transaction semantics probe; fixture tables, not production migration."""
import argparse
import json
from pathlib import Path
import sqlite3
import tempfile


def run(evidence):
    observations=[]
    def record(state, **fields):
        observations.append({"state":state,**fields})

    def trace(connection, name):
        connection.set_trace_callback(lambda statement:record("sql",connection=name,statement=statement))

    with tempfile.TemporaryDirectory(prefix="cx-index-sqlite-read-contract-") as directory:
        path=Path(directory)/"read-contract-fixture.sqlite"
        writer=sqlite3.connect(path,isolation_level=None)
        # These narrowly defined fixture-only relations are an independent
        # oracle for request-level transactions. Not CX-Index physical schema.
        mode=writer.execute("PRAGMA journal_mode=WAL").fetchone()[0]
        assert mode=="wal"
        writer.execute("PRAGMA foreign_keys=ON")
        writer.executescript("""
            CREATE TABLE fixture_snapshot(id TEXT PRIMARY KEY);
            CREATE TABLE fixture_active(channel TEXT PRIMARY KEY, snapshot TEXT NOT NULL
                REFERENCES fixture_snapshot(id));
            CREATE TABLE fixture_record(snapshot TEXT NOT NULL REFERENCES fixture_snapshot(id),
                package_id TEXT NOT NULL, provider TEXT NOT NULL, registry TEXT NOT NULL,
                original_name TEXT NOT NULL, version TEXT NOT NULL,
                PRIMARY KEY(snapshot,package_id));
            INSERT INTO fixture_snapshot VALUES('A');
            INSERT INTO fixture_active VALUES('public','A');
            INSERT INTO fixture_record VALUES('A','fmt-vcpkg','vcpkg','vcpkg','fmt','1');
            INSERT INTO fixture_record VALUES('A','fmt-bcr','bcr','bcr','fmt','12');
        """)
        reader=sqlite3.connect(path.as_uri()+"?mode=ro",uri=True,isolation_level=None)
        try:
            trace(reader,"read-only")
            trace(writer,"writer")
            def current():
                return reader.execute("SELECT snapshot FROM fixture_active WHERE channel=?",("public",)).fetchone()[0]
            def rows(snapshot):
                return reader.execute("SELECT package_id,provider,registry,original_name,version "
                                      "FROM fixture_record WHERE snapshot=? ORDER BY package_id",
                                      (snapshot,)).fetchall()
            reader.execute("BEGIN")
            pinned=current()
            a=rows(pinned)
            assert pinned=="A" and a==[("fmt-bcr","bcr","bcr","fmt","12"),
                                      ("fmt-vcpkg","vcpkg","vcpkg","fmt","1")]
            record("first-request-pinned",snapshot=pinned,rows=a)
            # Publish the next distinct snapshot and flip active atomically.
            writer.execute("BEGIN IMMEDIATE")
            writer.execute("INSERT INTO fixture_snapshot VALUES(?)",("B",))
            writer.execute("INSERT INTO fixture_record VALUES(?,?,?,?,?,?)",
                           ("B","fmt-vcpkg","vcpkg","vcpkg","fmt","2"))
            writer.execute("INSERT INTO fixture_record VALUES(?,?,?,?,?,?)",
                           ("B","fmt-bcr","bcr","bcr","fmt","13"))
            writer.execute("UPDATE fixture_active SET snapshot=? WHERE channel=?",("B","public"))
            writer.execute("COMMIT")
            # Existing read transaction remains one consistent snapshot.
            assert current()=="A" and rows(pinned)==a
            record("read-after-other-commit",snapshot=current(),rows=rows(pinned))
            reader.execute("COMMIT")
            reader.execute("BEGIN")
            pinned_new=current()
            b=rows(pinned_new)
            assert pinned_new=="B" and b==[("fmt-bcr","bcr","bcr","fmt","13"),
                                           ("fmt-vcpkg","vcpkg","vcpkg","fmt","2")]
            assert rows("A")==a
            record("next-request",snapshot=pinned_new,rows=b,retained_a=rows("A"))
            reader.execute("COMMIT")
            writer.execute("BEGIN IMMEDIATE")
            writer.execute("INSERT INTO fixture_snapshot VALUES(?)",("C",))
            writer.execute("UPDATE fixture_active SET snapshot=? WHERE channel=?",("C","public"))
            writer.execute("ROLLBACK")
            reader.execute("BEGIN")
            assert current()=="B" and rows("C")==[]
            record("rollback-keeps-active",snapshot=current())
            reader.execute("COMMIT")
            denied=False
            try:
                # Intended read-only connection must not modify fixture.
                reader.execute("UPDATE fixture_active SET snapshot=? WHERE channel=?",("A","public"))
            except sqlite3.OperationalError:
                denied=True
            assert denied and current()=="B"
            record("read-only-connection",write_denied=denied,snapshot=current())
        finally:
            reader.close()
            writer.close()
            evidence.write_text("".join(json.dumps(row)+"\n" for row in observations),encoding="utf-8")
    return observations


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--evidence",type=Path,required=True)
    args=parser.parse_args()
    run(args.evidence)
    print("Actual SQLite request pin/publication rollback/read-only connection contract PASS (fixture only)")
