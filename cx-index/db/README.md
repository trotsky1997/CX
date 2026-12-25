# CX-Index canonical service SQLite database
This is a local implementation of cx-index-db/1, independent from the
existing offline SQLite index/cache and immutable publication shards.
PostgreSQL is no longer required. The unexecuted original PG migrations
and fixtures are preserved verbatim in `legacy-postgresql/` for history;
they are not current migrations or proof of PG acceptance.

Use SQLite 3.37+ with JSON1 and FTS5. All development tests create their
own temporary database, never operate on an existing catalog. From CX root:

```sh
python3 -m unittest discover -s cx-index/db/tests -p 'test_*.py' -v
```

The real production SQL lives in `migrations/0001–0004`. Apply through
`database.py:migrate` with a dedicated trusted writer (foreign keys enabled,
WAL, recursive triggers, explicit transactions). Migrations are sequential;
the runner skips an already applied version, not a failed or missing version.
The strict tables and native JSON functions validate SQLite coordinate fields:
use `coordinate(db,"known",value)`, or the exactly tagged unknown/not-applicable
states. JSON coordinate strings must use SQLite's native canonical object
serialization; SQL NULL, extra keys, reordered or noncanonical coordinate text
are rejected so UNIQUE cannot silently collapse or duplicate typed identity.
Settings/observations preserve JSON object values without ordering version
comparators or inferring binary compatibility.

`source_checkpoint`, `raw_document`, `observation`, `coverage`, `ingest_run`,
`ingest_page` retain source scope, exact token, failure and cursor evidence.
A repeated page key is read from its unique existing row rather than overwriting
the original observation. Record identity/observation ancestry uses composite
foreign keys and triggers. An old observation may be referenced in a new
partial snapshot in the same scope. No inferred explicit withdrawal from
incomplete evidence. Feature/component/dependency/alias/source authorization
facts are observation-owned, immutable after publication; explicit source
binding is not solver resolution, and material authorization is separate
from locator, capability or availability.

Trusted writer publication uses `database.publish(db,channel,candidate,expected,manifest_json)`,
a BEGIN IMMEDIATE transaction inserting into the publish_snapshot view;
its INSTEAD OF trigger validates current pointer, candidate and coverage,
seals associated checkpoints, inserts publication, changes snapshot, creates
derived search entries, and switches pointer. Any failure rolls back. No
anonymous SQL writer access; the read service must use readonly connections
and explicit snapshot pin. Separate channels have one active pointer each.
Published membership/history is append-only. Manifest remains a reference to
existing relative shard layout; full manifest schema/path/shard verification
and external publishing are separate integration scope.

Read exact names and stable ordered keyset from search_record:
`WHERE snapshot_id=? AND (canonical_name,stable_id,scope_key)>(?,?,?)
 ORDER BY canonical_name,stable_id,scope_key LIMIT ?`. A prefix can use
BINARY half-open ranges; full text uses parameterized FTS5 MATCH joining rowid
to search_record and explicit snapshot. FTS tokenization is discovery only,
not package identity or version compare. The reverse index only contains
asserted source bindings, not inferred resolution. Search is built transactionally
during publication; readers pin their original WAL snapshot until they end their
transaction. All public users access the DB only through a permission-controlled
read-only service; no direct untrusted SQL connection, network, or deployment.
No CLI parity, compressed shard export, authorization of downloads, HTTP
or external publication is claimed by these database fixtures.

### Connection budget and process reopen
`connect(path,readonly=False,busy_timeout_ms=2000)` accepts an integer
milliseconds budget from 0 through 60000 (0 means no wait). It configures
the SQLite busy handler on connection creation before the first WAL PRAGMA,
so opening and ordinary write-lock acquisition observe one budget. SQLite's
busy handler can return SQLITE_BUSY when contention is not resolvable; the
trusted publisher does not hide it or retry an ambiguous transaction.
After a failed BEGIN IMMEDIATE no publication effects are present; the caller
can choose to retry in a fresh transaction with the same expected predecessor.
A real independent process fixture holds a writer lock during a finite child
busy wait, then releases and closes it. A freshly invoked publisher process
commits and exits; a third reader process opens the existing database read-only
and observes the committed pointer, immutable first timestamp, old observations,
sealed evidence and actual FTS rows. This is process-reopen persistence, not a
power-loss/crash-durability or throughput claim.
