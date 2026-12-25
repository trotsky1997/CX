-- SPDX-License-Identifier: Apache-2.0
-- Explicit local ingestion receipts and publication-bound SQLite search.
PRAGMA foreign_keys=ON;
PRAGMA recursive_triggers=ON;
BEGIN IMMEDIATE;
CREATE TEMP TABLE _migration_guard (version INTEGER NOT NULL CHECK(version=3)) STRICT;
INSERT INTO _migration_guard VALUES((SELECT migration FROM schema_version WHERE singleton=1));
DROP TABLE _migration_guard;
UPDATE schema_version SET migration=4 WHERE singleton=1;

CREATE TABLE ingest_run (
 id INTEGER PRIMARY KEY,
 checkpoint_id INTEGER NOT NULL UNIQUE REFERENCES source_checkpoint(id),
 run_key TEXT NOT NULL UNIQUE CHECK(run_key<>''),
 started_at TEXT NOT NULL CHECK(julianday(started_at) IS NOT NULL),
 finished_at TEXT CHECK(finished_at IS NULL OR julianday(finished_at) IS NOT NULL),
 state TEXT NOT NULL DEFAULT 'running' CHECK(state IN ('running','complete','partial','failed','blocked')),
 issue TEXT,
 CHECK((state='running')=(finished_at IS NULL)),
 CHECK(state<>'failed' OR (issue IS NOT NULL AND issue<>''))
) STRICT;
CREATE TABLE ingest_page (
 run_id INTEGER NOT NULL REFERENCES ingest_run(id),
 ordinal INTEGER NOT NULL CHECK(ordinal>=0),
 page_key TEXT NOT NULL CHECK(page_key<>''),
 request_cursor TEXT,
 next_cursor TEXT,
 status TEXT NOT NULL CHECK(status IN ('complete','partial','failed','blocked')),
 received_at TEXT NOT NULL CHECK(julianday(received_at) IS NOT NULL),
 document_id INTEGER REFERENCES raw_document(id),
 issue TEXT,
 PRIMARY KEY(run_id,ordinal),
 UNIQUE(run_id,page_key),
 CHECK(status<>'complete' OR document_id IS NOT NULL)
) STRICT;
CREATE TRIGGER ingest_run_insert BEFORE INSERT ON ingest_run
WHEN NEW.state<>'running' OR (SELECT sealed FROM source_checkpoint WHERE id=NEW.checkpoint_id)<>0
BEGIN SELECT RAISE(ABORT,'ingest must start running with unsealed checkpoint'); END;
CREATE TRIGGER ingest_run_transition BEFORE UPDATE ON ingest_run
WHEN OLD.state<>'running' OR NEW.state='running' OR NEW.id IS NOT OLD.id
 OR NEW.checkpoint_id IS NOT OLD.checkpoint_id OR NEW.run_key IS NOT OLD.run_key
 OR NEW.started_at IS NOT OLD.started_at
 OR (NEW.state='complete' AND (NOT EXISTS(SELECT 1 FROM ingest_page WHERE run_id=NEW.id)
   OR EXISTS(SELECT 1 FROM ingest_page WHERE run_id=NEW.id AND status<>'complete')))
 OR (SELECT sealed FROM source_checkpoint WHERE id=NEW.checkpoint_id)<>0
BEGIN SELECT RAISE(ABORT,'invalid ingest run transition'); END;
CREATE TRIGGER ingest_run_no_delete BEFORE DELETE ON ingest_run
BEGIN SELECT RAISE(ABORT,'ingest run is append-only'); END;
CREATE TRIGGER ingest_page_insert BEFORE INSERT ON ingest_page
WHEN NOT EXISTS(SELECT 1 FROM ingest_run r JOIN source_checkpoint c ON c.id=r.checkpoint_id
 WHERE r.id=NEW.run_id AND r.state='running' AND c.sealed=0
 AND (NEW.document_id IS NULL OR EXISTS (SELECT 1 FROM raw_document d
      WHERE d.id=NEW.document_id AND d.checkpoint_id=r.checkpoint_id)))
BEGIN SELECT RAISE(ABORT,'page requires running checkpoint and coherent document'); END;
CREATE TRIGGER ingest_page_no_update BEFORE UPDATE ON ingest_page
BEGIN SELECT RAISE(ABORT,'ingest page is append-only'); END;
CREATE TRIGGER ingest_page_no_delete BEFORE DELETE ON ingest_page
BEGIN SELECT RAISE(ABORT,'ingest page is append-only'); END;
CREATE TRIGGER ingest_seal_guard BEFORE UPDATE OF sealed ON source_checkpoint
WHEN NEW.sealed=1 AND EXISTS(SELECT 1 FROM ingest_run WHERE checkpoint_id=NEW.id AND state='running')
BEGIN SELECT RAISE(ABORT,'cannot seal running ingest'); END;

-- Provenance-qualified source alias and explicit material authorization.
-- An observed locator or capability is NOT authorization to consume material.
CREATE TABLE source_alias (
 observation_id INTEGER NOT NULL REFERENCES observation(id),
 alias_name TEXT COLLATE BINARY NOT NULL CHECK(alias_name<>''),
 target_package_id INTEGER NOT NULL,
 target_registry_id INTEGER NOT NULL,
 provenance TEXT NOT NULL CHECK(provenance<>''),
 PRIMARY KEY(observation_id,alias_name,target_package_id,target_registry_id),
 FOREIGN KEY(target_package_id,target_registry_id) REFERENCES package(id,registry_id)
) STRICT;
CREATE TABLE material_authorization (
 observation_id INTEGER PRIMARY KEY REFERENCES observation(id),
 decision TEXT NOT NULL CHECK(decision IN ('authorized','denied','unknown')),
 evidence TEXT CHECK(evidence IS NULL OR evidence<>''),
 CHECK(decision='unknown' OR evidence IS NOT NULL)
) STRICT;
CREATE TRIGGER alias_insert_guard BEFORE INSERT ON source_alias
WHEN (SELECT c.sealed FROM observation o JOIN source_checkpoint c ON c.id=o.checkpoint_id
 WHERE o.id=NEW.observation_id)=1
BEGIN SELECT RAISE(ABORT,'catalog evidence checkpoint is sealed'); END;
CREATE TRIGGER authorization_insert_guard BEFORE INSERT ON material_authorization
WHEN (SELECT c.sealed FROM observation o JOIN source_checkpoint c ON c.id=o.checkpoint_id
 WHERE o.id=NEW.observation_id)=1
BEGIN SELECT RAISE(ABORT,'catalog evidence checkpoint is sealed'); END;
CREATE TRIGGER alias_no_update BEFORE UPDATE ON source_alias BEGIN SELECT RAISE(ABORT,'catalog fact is append-only'); END;
CREATE TRIGGER alias_no_delete BEFORE DELETE ON source_alias BEGIN SELECT RAISE(ABORT,'catalog fact is append-only'); END;
CREATE TRIGGER authorization_no_update BEFORE UPDATE ON material_authorization BEGIN SELECT RAISE(ABORT,'catalog fact is append-only'); END;
CREATE TRIGGER authorization_no_delete BEFORE DELETE ON material_authorization BEGIN SELECT RAISE(ABORT,'catalog fact is append-only'); END;

-- Full text is only a derived discoverability projection. Identity/order use
-- exact BINARY name and stable record/scope; never conflate provider versions.
CREATE TABLE search_record (
 id INTEGER PRIMARY KEY,
 snapshot_id TEXT NOT NULL,
 stable_id TEXT COLLATE BINARY NOT NULL,
 scope_key TEXT COLLATE BINARY NOT NULL,
 registry_id INTEGER NOT NULL REFERENCES registry(id),
 canonical_name TEXT COLLATE BINARY NOT NULL,
 raw_version TEXT NOT NULL,
 description TEXT NOT NULL,
 availability TEXT NOT NULL,
 capability TEXT NOT NULL,
 UNIQUE(snapshot_id,stable_id,scope_key),
 FOREIGN KEY(snapshot_id,stable_id,scope_key) REFERENCES snapshot_record(snapshot_id,stable_id,scope_key)
) STRICT;
CREATE INDEX search_keyset ON search_record(snapshot_id,canonical_name,stable_id,scope_key);
CREATE INDEX search_provider ON search_record(snapshot_id,registry_id,canonical_name,stable_id,scope_key);
CREATE INDEX dependency_reverse ON dependency_member(target_registry_id,source_target_package_id,observation_id);
CREATE INDEX feature_name_index ON feature(name,observation_id);
CREATE INDEX variant_abi_index ON variant(abi,revision_id);
CREATE VIRTUAL TABLE search_fts USING fts5(canonical_name,description,content='search_record',content_rowid='id');
CREATE TRIGGER search_fts_insert AFTER INSERT ON search_record
BEGIN INSERT INTO search_fts(rowid,canonical_name,description)
 VALUES(NEW.id,NEW.canonical_name,NEW.description); END;
CREATE TRIGGER search_no_update BEFORE UPDATE ON search_record BEGIN SELECT RAISE(ABORT,'published search is immutable'); END;
CREATE TRIGGER search_no_delete BEFORE DELETE ON search_record BEGIN SELECT RAISE(ABORT,'published search is immutable'); END;
CREATE VIEW search_source AS
 SELECT sr.snapshot_id,sr.stable_id,sr.scope_key,sr.registry_id,p.canonical_name,v.raw_version,
 CASE WHEN json_type(o.normalized,'$.description')='text' THEN json_extract(o.normalized,'$.description') ELSE '' END AS description,
 sr.availability,sr.capability
 FROM snapshot_record sr JOIN record_identity r ON r.stable_id=sr.stable_id
 JOIN revision rv ON rv.id=r.revision_id JOIN version v ON v.id=rv.version_id
 JOIN package p ON p.id=v.package_id JOIN observation o ON o.id=sr.observation_id
 JOIN snapshot s ON s.id=sr.snapshot_id AND s.state='published'
 JOIN publication pub ON pub.snapshot_id=s.id;
-- Backfill already published snapshots during migration, then populate atomically
-- when future publication commits; trigger execution is part of the writer tx.
INSERT INTO search_record(snapshot_id,stable_id,scope_key,registry_id,canonical_name,raw_version,description,availability,capability)
 SELECT * FROM search_source;
CREATE TRIGGER snapshot_search_insert AFTER UPDATE OF state ON snapshot
WHEN NEW.state='published'
BEGIN
 INSERT INTO search_record(snapshot_id,stable_id,scope_key,registry_id,canonical_name,raw_version,description,availability,capability)
 SELECT * FROM search_source WHERE snapshot_id=NEW.id;
END;
COMMIT;
