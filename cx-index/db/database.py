# SPDX-License-Identifier: Apache-2.0
"""Local canonical SQLite catalog service boundary; no sockets or deployments."""
from pathlib import Path
import sqlite3

MIGRATIONS = Path(__file__).resolve().parent / "migrations"

def connect(path, *, readonly=False, busy_timeout_ms=2000):
    """Open a scoped connection with one bounded busy timeout (milliseconds)."""
    if type(busy_timeout_ms) is not int or not 0 <= busy_timeout_ms <= 60000:
        raise ValueError("busy_timeout_ms must be an integer from 0 through 60000")
    path = Path(path).resolve()
    # sqlite3.connect installs the busy handler before the first PRAGMA;
    # WAL mode acquisition is therefore subject to the same configured wait.
    options = dict(isolation_level=None, timeout=busy_timeout_ms / 1000)
    if readonly:
        db = sqlite3.connect(path.as_uri() + "?mode=ro", uri=True, **options)
    else:
        db = sqlite3.connect(path, **options)
    try:
        if not readonly:
            db.execute("PRAGMA journal_mode=WAL")
        db.execute("PRAGMA foreign_keys=ON")
        db.execute("PRAGMA recursive_triggers=ON")
        if readonly:
            db.execute("PRAGMA query_only=ON")
        return db
    except BaseException:
        db.close()
        raise

def migrate(db, *, target=4):
    """Apply only sequential production SQL; neither older PG nor offline index reused."""
    if target not in range(1,5) or db.in_transaction:
        raise ValueError("migration target/transaction")
    exists=db.execute("SELECT 1 FROM sqlite_schema WHERE type='table' AND name='schema_version'").fetchone()
    version=0
    if exists:
        row=db.execute("SELECT format,migration FROM schema_version WHERE singleton=1").fetchone()
        if row is None or row[0]!="cx-index-db/1" or row[1] not in range(1,5):
            raise ValueError("unknown database format")
        version=row[1]
    if version>target: raise ValueError("downgrade unsupported")
    for file in sorted(MIGRATIONS.glob("*.sql")):
        i=int(file.name[:4])
        if version<i<=target:
            try:
                db.executescript(file.read_text(encoding="utf-8"))
            except BaseException:
                if db.in_transaction: db.rollback()
                raise
            version=i
    if version!=target:
        raise RuntimeError("missing migration")
    return version

def coordinate(db, state, value=None):
    """Generate the canonical exact coordinate representation inside SQLite."""
    if state=="known" and isinstance(value,str):
        return db.execute("SELECT json_object('state','known','value',?)",(value,)).fetchone()[0]
    if state in ("unknown","not-applicable") and value is None:
        return db.execute("SELECT json_object('state',?)",(state,)).fetchone()[0]
    raise ValueError("invalid coordinate")

def publish(db, channel, candidate, expected, manifest):
    """Trusted writer operation. The SQL trigger owns all validation/effects."""
    if db.in_transaction:
        raise ValueError("publication must own transaction")
    db.execute("BEGIN IMMEDIATE")
    try:
        db.execute("INSERT INTO publish_snapshot VALUES(?,?,?,?)",
                   (channel,candidate,expected,manifest))
        db.commit()
    except BaseException:
        db.rollback()
        raise
    return candidate
