# CX-Index SQLite canonical database (01.27 draft)

The user selected SQLite for the canonical website service; existing offline
SQLite shard/index and cx-package/1, cx-index/1, cx-catalog-publication/1
contracts stay separate. The original PostgreSQL source/tests are retained
verbatim only as historical, unexecuted evidence. No PostgreSQL run is claimed.

Primary references: [SQLite STRICT tables](https://www.sqlite.org/stricttables.html)
and [JSON functions](https://www.sqlite.org/json1.html) underlie typed database
rows and exact canonical coordinate representation; [foreign keys](https://www.sqlite.org/foreignkeys.html)
must be enabled per connection. [Isolation](https://www.sqlite.org/isolation.html)
and [WAL](https://www.sqlite.org/wal.html) explain independent committed reader
views and serialized writers. [FTS5](https://www.sqlite.org/fts5.html) is used
only for text discovery, with external-content rowid linking; it is not
a package comparison or resolver.

Four production migrations: identities/observation/coverage with composite
FKs and exact source-qualified identity, publication transaction + append-only
evidence, observation-owned features/components/dependency alternatives,
and explicit ingestion page receipts, aliases, authorization and derived
snapshot search/reverse indexes. Relative shard manifest references are stored;
full manifest validation and file export remain separate. Dedicated Python
SQLite tests execute the actual SQL files, not a synthetic schema.
Independent on-disk WAL reader/writer instrumentation tests a late failure
inside the actual publication trigger, including rollback of sealed
checkpoints, publication row, snapshot state, search rows and pointer, then
successful commit with reader pinned to original snapshot, stale predecessor
rejection, retained last-known-good observation and immutable history.
Test fixtures include vcpkg port revision, Conan recipe/package revision and
Conda subdir, same-name provider separation, incomparable versions, variant
ABI and explicit dependency versus ambiguous unresolved. No service listener,
HTTP, CLI parity, gzip-shard export, Windows runtime or external deploy.

The next local fixture explicitly executes the original withdrawal,
restoration, removal and restoration transaction sequence with five
immutable snapshots, rejects unsubstantiated destructive observations
and direct backwards pointer movement, retains default absence of
authorization despite observed/available metadata. Out-of-order migration
SQL must fail with the current schema version unchanged.
Structured source fixture fields explicitly retain vcpkg revision_kind
port-version and provider_order seven; Conan recipe-revision rrev-a and
artifact package_revision prev-a; Conda subdir linux-64 with build number
zero. These deliberately local structured test records are not claims of
actual upstream package ingestion (separate catalog bridge).

## Actual local acceptance
Production migrations 0001–0004 executed on real temporary on-disk SQLite
3.55.0 databases; `python3 -m unittest discover -s cx-index/db/tests
-p 'test_*.py' -v` **9/9 EXIT0**. Eight unit tests cover sequential migration and
rollback on wrong version, same-name identity/typed coordinates/provider
revision and ABI, correct observation ancestry, exact ingestion page receipt
idempotence, partial inferred-withdraw denial, observation-owned dependency
alternatives/alias/auth, actual FTS5/exact/prefix/keyset, and explicit five-snapshot
withdraw→restore→remove→restore history. A separate independent
two-connection WAL instrumentation test injected late pointer failure and
observed sealed=0, candidate ready, publication/search rows=0, old pointer;
then successful commit, still-pinned reader s1 versus writer s2, subsequent
reader new transaction s2, immutable prior timestamp, retained one old
metadata-only observation, two sealed checkpoints, zero inferred deltas
and stale predecessor rejection. Actual read-only connection rejected write.
The 01.27 four P0 database-only scopes (identity, structured dependency/
authorization, ingestion evidence, transactional publication) have local
SQL execution/test evidence. P1 search/index subset passed but CLI gzip/shard
export and end-to-end DB/CLI parity remain open. Separate ingestion bridge,
HTTP/browser integration, full manifest/shard validation and deployment
remain unaccepted.

### Connection busy budget and process restart
[SQLite busy timeout](https://www.sqlite.org/c3ref/busy_timeout.html)
defines per-connection bounded busy waiting and SQLITE_BUSY; [transaction
semantics](https://www.sqlite.org/lang_transaction.html) specify that an active
writer can reject BEGIN IMMEDIATE in another connection. Python's
[sqlite3.connect](https://docs.python.org/3/library/sqlite3.html#sqlite3.connect)
accepts timeout on opening. The service helper now validates 0–60000 integer
milliseconds (default unchanged at 2000), and installs it before the first
WAL statement by configuring sqlite3.connect. The full old SQL suite remains;
new unit tests check exact PRAGMA values on writer and read-only connections,
invalid input before touching a file, and a real independent process probe
checks SQLITE_BUSY while its parent keeps the actual writer lock, no partial
candidate effects, no residual transaction. After closing parent and child,
a fresh process publishes the ready snapshot and exits, then a separate
read-only process reopens the committed database, retaining earlier timestamp,
history, old observation, sealed evidence and FTS. Observed wait is an
instrumentation value for one bounded operation, never a performance baseline.
No socket, HTTP, deployment, crash or external durability claim.
First execution of every discovered test in the isolated db-only tree passed
the 11 DB-owned original/new checks, but the two separately integrated
catalog-ingestion tests could not read their unchanged sibling fixture
file. The exact existing snapshot-cursor-contract.json from the selected
source was added to the isolated tree before rerunning, with no edits to
their tests or importer.

Actual rerun of all discovered db tests with the unchanged sibling catalog
fixture present: **13/13 EXIT0** (original 9 DB scopes, two integrated
ingestion cases, and two new connection/process tests). The independent child
configured 120 ms, returned actual SQLITE_BUSY code 5 after observed 121.6 ms,
held no residual transaction, and active pointer s1/new facts absent.
The freshly invoked publisher then committed s2 and exited; separate read-only
process reopened with active s2, two historical publication timestamps
(including unchanged first), two sealed checkpoints, two FTS rows,
retained observation and query_only=1. This is actual separate-process
committed persistence. First isolated dependency-copy error is retained in raw
log; final source populated without modifying the existing importer tests.
