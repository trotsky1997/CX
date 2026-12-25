# CX-Index PostgreSQL schema (development only)

A fresh, explicitly owned test database is required. **Never run the fixture or
migration on an existing production database.** Migration 0001 is intentionally
single-application; attempting to repeat it errors instead of masking versions.

Use PostgreSQL 18 as the initial documented target. From the CX repository run:
```sh
psql --dbname "$CX_INDEX_TEST_DSN" -v ON_ERROR_STOP=1 -f cx-index/db/migrations/0001_catalog_identity.sql
psql --dbname "$CX_INDEX_TEST_DSN" -v ON_ERROR_STOP=1 -f cx-index/db/tests/0001_catalog_identity.sql
psql --dbname "$CX_INDEX_TEST_DSN" -v ON_ERROR_STOP=1 -f cx-index/db/tests/0001_catalog_identity_trace.sql
```

The first fixture uses a rolled-back transaction. The independent trace reads actual
installed constraints and verifies no fixture data survives. This schema slice is
internal staging only: do not expose a database or enable publication. Snapshot
membership permits an explicit earlier observation within the same scope; no
automatic withdrawal/merge, active pointer, authorization or hosted service exists
in this slice. Existing cx-index/index.json and SQLite readers remain unchanged.

Migration 0002 adds the local publication transaction foundation. Run 0001's
fixtures **before** upgrading because the new staging guards deliberately alter
the schema contract. Then in the same empty dedicated test database run:

```sh
psql --dbname "$CX_INDEX_TEST_DSN" -v ON_ERROR_STOP=1 -f cx-index/db/migrations/0002_snapshot_publication.sql
psql --dbname "$CX_INDEX_TEST_DSN" -v ON_ERROR_STOP=1 -f cx-index/db/tests/0002_snapshot_publication.sql
psql --dbname "$CX_INDEX_TEST_DSN" -v ON_ERROR_STOP=1 -f cx-index/db/tests/0002_snapshot_publication_trace.sql
```

Only a trusted SQL migration/maintenance owner may invoke this function; the
public read role, service and grants are not implemented. The SQL scripts do
not deploy or publish outside the test database. Multi-session concurrency,
automatic effective delta computation and manifest shard validation remain
separate gates. The source-only fixtures have not run.

Run migration 0003 only after 0001 and 0002's fixtures:

```sh
psql --dbname "$CX_INDEX_TEST_DSN" -v ON_ERROR_STOP=1 -f cx-index/db/migrations/0003_dependency_facts.sql
psql --dbname "$CX_INDEX_TEST_DSN" -v ON_ERROR_STOP=1 -f cx-index/db/tests/0003_dependency_facts.sql
psql --dbname "$CX_INDEX_TEST_DSN" -v ON_ERROR_STOP=1 -f cx-index/db/tests/0003_dependency_facts_trace.sql
```

Observation-owned dependency facts are append-only, cannot be added after
checkpoint sealing and do not run a solver. The publication-bound view is
an internal evidence projection, not a deployed service or authorization.
