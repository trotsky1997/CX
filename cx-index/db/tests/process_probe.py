# SPDX-License-Identifier: Apache-2.0
"""Independent child process exercising the actual SQLite DB boundary."""
import json
import os
import pathlib
import sqlite3
import sys
import time

sys.path.insert(0,str(pathlib.Path(__file__).resolve().parents[1]))
from database import connect,publish
from fixtures import manifest

def main():
    mode,path,budget=sys.argv[1:4]
    timeout=int(budget)
    db=connect(path,readonly=(mode=="read"),busy_timeout_ms=timeout)
    try:
        result={"pid":os.getpid(),"busy_timeout_ms":db.execute("PRAGMA busy_timeout").fetchone()[0]}
        if mode=="contend":
            print(json.dumps(result),flush=True)
            if sys.stdin.readline().strip()!="go":
                raise RuntimeError("expected parent acquisition barrier")
            start=time.monotonic()
            try:
                publish(db,"stable","s2","s1",manifest("s2"))
            except sqlite3.OperationalError as error:
                result.update(status="busy",code=error.sqlite_errorcode,
                    waited_ms=(time.monotonic()-start)*1000,
                    in_transaction=db.in_transaction,
                    active=db.execute("SELECT active_snapshot FROM publication_channel").fetchone()[0])
            else:
                result["status"]="unexpected-publish"
        elif mode=="publish":
            result.update(status="published",active=publish(db,"stable","s2","s1",manifest("s2")))
        elif mode=="read":
            db.execute("BEGIN")
            result.update(status="reopened",
                active=db.execute("SELECT active_snapshot FROM publication_channel").fetchone()[0],
                history=db.execute("SELECT snapshot_id,published_at FROM publication ORDER BY snapshot_id").fetchall(),
                records=db.execute("SELECT snapshot_id,stable_id,observation_id,availability,capability FROM snapshot_record ORDER BY snapshot_id").fetchall(),
                sealed=db.execute("SELECT sum(sealed) FROM source_checkpoint").fetchone()[0],
                fts=db.execute("SELECT s.snapshot_id,s.stable_id FROM search_fts JOIN search_record s ON s.id=search_fts.rowid WHERE search_fts MATCH ? ORDER BY s.snapshot_id",("formatting",)).fetchall(),
                query_only=db.execute("PRAGMA query_only").fetchone()[0])
            db.commit()
        else:
            raise ValueError("unknown child operation")
        print(json.dumps(result),flush=True)
    finally:
        db.close()

if __name__=="__main__":
    main()
