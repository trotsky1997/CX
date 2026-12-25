-- SPDX-License-Identifier: Apache-2.0
-- Atomic SQLite publication. Trusted writer only; reader connections are query_only.
PRAGMA foreign_keys=ON;
PRAGMA recursive_triggers=ON;
BEGIN IMMEDIATE;
CREATE TEMP TABLE _migration_guard (version INTEGER NOT NULL CHECK(version=1)) STRICT;
INSERT INTO _migration_guard VALUES((SELECT migration FROM schema_version WHERE singleton=1));
DROP TABLE _migration_guard;
UPDATE schema_version SET migration=2 WHERE singleton=1;
ALTER TABLE source_checkpoint ADD COLUMN sealed INTEGER NOT NULL DEFAULT 0 CHECK(sealed IN (0,1));
CREATE TRIGGER provider_append_only_update BEFORE UPDATE ON provider
BEGIN SELECT RAISE(ABORT,'catalog fact is append-only'); END;
CREATE TRIGGER provider_append_only_delete BEFORE DELETE ON provider
BEGIN SELECT RAISE(ABORT,'catalog fact is append-only'); END;
CREATE TRIGGER registry_append_only_update BEFORE UPDATE ON registry
BEGIN SELECT RAISE(ABORT,'catalog fact is append-only'); END;
CREATE TRIGGER registry_append_only_delete BEFORE DELETE ON registry
BEGIN SELECT RAISE(ABORT,'catalog fact is append-only'); END;
CREATE TRIGGER package_append_only_update BEFORE UPDATE ON package
BEGIN SELECT RAISE(ABORT,'catalog fact is append-only'); END;
CREATE TRIGGER package_append_only_delete BEFORE DELETE ON package
BEGIN SELECT RAISE(ABORT,'catalog fact is append-only'); END;
CREATE TRIGGER version_append_only_update BEFORE UPDATE ON version
BEGIN SELECT RAISE(ABORT,'catalog fact is append-only'); END;
CREATE TRIGGER version_append_only_delete BEFORE DELETE ON version
BEGIN SELECT RAISE(ABORT,'catalog fact is append-only'); END;
CREATE TRIGGER revision_append_only_update BEFORE UPDATE ON revision
BEGIN SELECT RAISE(ABORT,'catalog fact is append-only'); END;
CREATE TRIGGER revision_append_only_delete BEFORE DELETE ON revision
BEGIN SELECT RAISE(ABORT,'catalog fact is append-only'); END;
CREATE TRIGGER variant_append_only_update BEFORE UPDATE ON variant
BEGIN SELECT RAISE(ABORT,'catalog fact is append-only'); END;
CREATE TRIGGER variant_append_only_delete BEFORE DELETE ON variant
BEGIN SELECT RAISE(ABORT,'catalog fact is append-only'); END;
CREATE TRIGGER artifact_append_only_update BEFORE UPDATE ON artifact
BEGIN SELECT RAISE(ABORT,'catalog fact is append-only'); END;
CREATE TRIGGER artifact_append_only_delete BEFORE DELETE ON artifact
BEGIN SELECT RAISE(ABORT,'catalog fact is append-only'); END;
CREATE TRIGGER record_identity_append_only_update BEFORE UPDATE ON record_identity
BEGIN SELECT RAISE(ABORT,'catalog fact is append-only'); END;
CREATE TRIGGER record_identity_append_only_delete BEFORE DELETE ON record_identity
BEGIN SELECT RAISE(ABORT,'catalog fact is append-only'); END;
CREATE TRIGGER raw_document_append_only_update BEFORE UPDATE ON raw_document
BEGIN SELECT RAISE(ABORT,'catalog fact is append-only'); END;
CREATE TRIGGER raw_document_append_only_delete BEFORE DELETE ON raw_document
BEGIN SELECT RAISE(ABORT,'catalog fact is append-only'); END;
CREATE TRIGGER observation_append_only_update BEFORE UPDATE ON observation
BEGIN SELECT RAISE(ABORT,'catalog fact is append-only'); END;
CREATE TRIGGER observation_append_only_delete BEFORE DELETE ON observation
BEGIN SELECT RAISE(ABORT,'catalog fact is append-only'); END;
CREATE TRIGGER coverage_append_only_update BEFORE UPDATE ON coverage
BEGIN SELECT RAISE(ABORT,'catalog fact is append-only'); END;
CREATE TRIGGER coverage_append_only_delete BEFORE DELETE ON coverage
BEGIN SELECT RAISE(ABORT,'catalog fact is append-only'); END;

CREATE TRIGGER checkpoint_delete_guard BEFORE DELETE ON source_checkpoint
BEGIN SELECT RAISE(ABORT,'catalog checkpoint is append-only'); END;
CREATE TRIGGER checkpoint_seal_guard BEFORE UPDATE ON source_checkpoint
WHEN OLD.sealed<>0 OR NEW.sealed<>1
 OR NEW.id IS NOT OLD.id OR NEW.registry_id IS NOT OLD.registry_id
 OR NEW.scope_key IS NOT OLD.scope_key OR NEW.upstream_token IS NOT OLD.upstream_token
 OR NEW.collector_version IS NOT OLD.collector_version OR NEW.source_schema IS NOT OLD.source_schema
 OR NEW.observed_at IS NOT OLD.observed_at OR NEW.upstream_event_at IS NOT OLD.upstream_event_at
BEGIN SELECT RAISE(ABORT,'catalog checkpoint may only be sealed once'); END;
CREATE TRIGGER raw_document_checkpoint_guard BEFORE INSERT ON raw_document
WHEN (SELECT sealed FROM source_checkpoint WHERE id=NEW.checkpoint_id)=1
BEGIN SELECT RAISE(ABORT,'catalog checkpoint is sealed'); END;
CREATE TRIGGER observation_checkpoint_guard BEFORE INSERT ON observation
WHEN (SELECT sealed FROM source_checkpoint WHERE id=NEW.checkpoint_id)=1
BEGIN SELECT RAISE(ABORT,'catalog checkpoint is sealed'); END;
CREATE TRIGGER coverage_checkpoint_guard BEFORE INSERT ON coverage
WHEN (SELECT sealed FROM source_checkpoint WHERE id=NEW.checkpoint_id)=1
BEGIN SELECT RAISE(ABORT,'catalog checkpoint is sealed'); END;

CREATE TRIGGER snapshot_start_guard BEFORE INSERT ON snapshot
WHEN NEW.state<>'staging'
BEGIN SELECT RAISE(ABORT,'snapshot must start staging'); END;
CREATE TRIGGER snapshot_transition_guard BEFORE UPDATE ON snapshot
WHEN NEW.id IS NOT OLD.id OR NEW.parent_id IS NOT OLD.parent_id OR NEW.created_at IS NOT OLD.created_at
 OR NOT ((OLD.state='staging' AND NEW.state IN ('ready','failed'))
         OR (OLD.state='ready' AND NEW.state IN ('published','failed')))
BEGIN SELECT RAISE(ABORT,'invalid snapshot transition'); END;
CREATE TRIGGER snapshot_delete_guard BEFORE DELETE ON snapshot
WHEN OLD.state NOT IN ('staging','failed')
BEGIN SELECT RAISE(ABORT,'ready/published snapshot is immutable'); END;
CREATE TABLE change_event (
    snapshot_id TEXT COLLATE BINARY NOT NULL,
    registry_id INTEGER NOT NULL,
    scope_key TEXT COLLATE BINARY NOT NULL,
    stable_id TEXT COLLATE BINARY NOT NULL,
    event_kind TEXT NOT NULL CHECK(event_kind IN ('add','update','remove','yank','withdraw','restore')),
    evidence_kind TEXT NOT NULL CHECK(evidence_kind IN ('explicit-upstream','complete-comparable-scope','observation')),
    evidence_checkpoint INTEGER NOT NULL,
    evidence_dimension TEXT NOT NULL,
    reason TEXT NOT NULL CHECK(reason <> ''),
    PRIMARY KEY(snapshot_id,registry_id,scope_key,stable_id,event_kind),
    FOREIGN KEY(snapshot_id,registry_id,scope_key) REFERENCES snapshot_scope(snapshot_id,registry_id,scope_key),
    FOREIGN KEY(stable_id,registry_id) REFERENCES record_identity(stable_id,registry_id),
    FOREIGN KEY(evidence_checkpoint,registry_id,scope_key) REFERENCES source_checkpoint(id,registry_id,scope_key),
    FOREIGN KEY(evidence_checkpoint,evidence_dimension) REFERENCES coverage(checkpoint_id,dimension),
    CHECK(event_kind NOT IN ('remove','yank','withdraw') OR
          evidence_kind IN ('explicit-upstream','complete-comparable-scope'))
) STRICT;

CREATE TRIGGER snapshot_scope_guard_insert BEFORE INSERT ON snapshot_scope
WHEN (SELECT state FROM snapshot WHERE id=NEW.snapshot_id) IS NOT 'staging'
BEGIN SELECT RAISE(ABORT,'snapshot membership is frozen'); END;
CREATE TRIGGER snapshot_scope_guard_update BEFORE UPDATE ON snapshot_scope
WHEN (SELECT state FROM snapshot WHERE id=NEW.snapshot_id) IS NOT 'staging' OR OLD.snapshot_id IS NOT NEW.snapshot_id
BEGIN SELECT RAISE(ABORT,'snapshot membership is frozen'); END;
CREATE TRIGGER snapshot_scope_guard_delete BEFORE DELETE ON snapshot_scope
WHEN (SELECT state FROM snapshot WHERE id=OLD.snapshot_id) IS NOT 'staging'
BEGIN SELECT RAISE(ABORT,'snapshot membership is frozen'); END;
CREATE TRIGGER snapshot_record_guard_insert BEFORE INSERT ON snapshot_record
WHEN (SELECT state FROM snapshot WHERE id=NEW.snapshot_id) IS NOT 'staging'
BEGIN SELECT RAISE(ABORT,'snapshot membership is frozen'); END;
CREATE TRIGGER snapshot_record_guard_update BEFORE UPDATE ON snapshot_record
WHEN (SELECT state FROM snapshot WHERE id=NEW.snapshot_id) IS NOT 'staging' OR OLD.snapshot_id IS NOT NEW.snapshot_id
BEGIN SELECT RAISE(ABORT,'snapshot membership is frozen'); END;
CREATE TRIGGER snapshot_record_guard_delete BEFORE DELETE ON snapshot_record
WHEN (SELECT state FROM snapshot WHERE id=OLD.snapshot_id) IS NOT 'staging'
BEGIN SELECT RAISE(ABORT,'snapshot membership is frozen'); END;
CREATE TRIGGER change_event_guard_insert BEFORE INSERT ON change_event
WHEN (SELECT state FROM snapshot WHERE id=NEW.snapshot_id) IS NOT 'staging'
BEGIN SELECT RAISE(ABORT,'snapshot membership is frozen'); END;
CREATE TRIGGER change_event_guard_update BEFORE UPDATE ON change_event
WHEN (SELECT state FROM snapshot WHERE id=NEW.snapshot_id) IS NOT 'staging' OR OLD.snapshot_id IS NOT NEW.snapshot_id
BEGIN SELECT RAISE(ABORT,'snapshot membership is frozen'); END;
CREATE TRIGGER change_event_guard_delete BEFORE DELETE ON change_event
WHEN (SELECT state FROM snapshot WHERE id=OLD.snapshot_id) IS NOT 'staging'
BEGIN SELECT RAISE(ABORT,'snapshot membership is frozen'); END;
CREATE TABLE publication (
    snapshot_id TEXT COLLATE BINARY PRIMARY KEY REFERENCES snapshot(id),
    manifest TEXT NOT NULL CHECK((CASE WHEN json_valid(manifest) THEN json_type(manifest)='object' ELSE 0 END)),
    published_at TEXT NOT NULL CHECK(julianday(published_at) IS NOT NULL),
    CHECK(CASE WHEN json_valid(manifest) THEN json_extract(manifest,'$.snapshotId') IS snapshot_id ELSE 0 END)
) STRICT;
CREATE TRIGGER publication_append_only_update BEFORE UPDATE ON publication
BEGIN SELECT RAISE(ABORT,'catalog fact is append-only'); END;
CREATE TRIGGER publication_append_only_delete BEFORE DELETE ON publication
BEGIN SELECT RAISE(ABORT,'catalog fact is append-only'); END;
CREATE TABLE publication_channel (
    channel TEXT COLLATE BINARY PRIMARY KEY CHECK(channel <> ''),
    active_snapshot TEXT COLLATE BINARY REFERENCES publication(snapshot_id)
) STRICT;


-- A new publication pointer is always a ready candidate with the previous
-- active snapshot as parent. SQLite serializes writers; an application must
-- execute INSERT into this view in BEGIN IMMEDIATE and commit only on success.
CREATE TRIGGER channel_transition BEFORE UPDATE ON publication_channel
WHEN NEW.channel IS NOT OLD.channel OR NEW.active_snapshot IS NULL
 OR NOT EXISTS (SELECT 1 FROM snapshot s JOIN publication p ON p.snapshot_id=s.id
  WHERE s.id=NEW.active_snapshot AND s.state='published' AND s.parent_id IS OLD.active_snapshot)
BEGIN SELECT RAISE(ABORT,'invalid publication channel transition'); END;
CREATE TRIGGER channel_start BEFORE INSERT ON publication_channel
WHEN NEW.active_snapshot IS NOT NULL
BEGIN SELECT RAISE(ABORT,'publication channel must start empty'); END;
CREATE TRIGGER channel_no_delete BEFORE DELETE ON publication_channel
BEGIN SELECT RAISE(ABORT,'publication channel cannot be deleted'); END;

CREATE VIEW publish_snapshot AS SELECT
 CAST(NULL AS TEXT) AS channel_name, CAST(NULL AS TEXT) AS candidate_id,
 CAST(NULL AS TEXT) AS expected_active, CAST(NULL AS TEXT) AS publication_manifest WHERE 0;
CREATE TRIGGER publish_snapshot_insert INSTEAD OF INSERT ON publish_snapshot
BEGIN
 SELECT CASE WHEN NOT EXISTS(SELECT 1 FROM publication_channel WHERE channel=NEW.channel_name
  AND active_snapshot IS NEW.expected_active)
  THEN RAISE(ABORT,'publication predecessor changed') END;
 SELECT CASE WHEN NOT EXISTS(SELECT 1 FROM snapshot WHERE id=NEW.candidate_id
  AND state='ready' AND parent_id IS NEW.expected_active)
  THEN RAISE(ABORT,'publication candidate not ready or parent differs') END;
 SELECT CASE WHEN NOT (CASE WHEN json_valid(NEW.publication_manifest) THEN
  json_type(NEW.publication_manifest)='object'
  AND json_extract(NEW.publication_manifest,'$.snapshotId') IS NEW.candidate_id
  ELSE 0 END) THEN RAISE(ABORT,'publication manifest snapshot mismatch') END;
 SELECT CASE WHEN NOT EXISTS(SELECT 1 FROM snapshot_scope WHERE snapshot_id=NEW.candidate_id)
  THEN RAISE(ABORT,'publication requires represented source scope') END;
 SELECT CASE WHEN EXISTS(SELECT 1 FROM snapshot_scope s WHERE s.snapshot_id=NEW.candidate_id
   AND (SELECT count(*) FROM coverage c WHERE c.checkpoint_id=s.checkpoint_id)<>3)
  THEN RAISE(ABORT,'publication scope needs current history target coverage') END;
 SELECT CASE WHEN EXISTS (SELECT 1 FROM change_event e JOIN coverage c
  ON c.checkpoint_id=e.evidence_checkpoint AND c.dimension=e.evidence_dimension
  WHERE e.snapshot_id=NEW.candidate_id AND e.evidence_kind='complete-comparable-scope'
  AND c.status<>'complete') THEN RAISE(ABORT,'partial evidence cannot infer removal/change') END;
 UPDATE source_checkpoint SET sealed=1 WHERE sealed=0 AND id IN (
  SELECT checkpoint_id FROM snapshot_scope WHERE snapshot_id=NEW.candidate_id
  UNION SELECT o.checkpoint_id FROM snapshot_record sr JOIN observation o ON o.id=sr.observation_id
    WHERE sr.snapshot_id=NEW.candidate_id
  UNION SELECT evidence_checkpoint FROM change_event WHERE snapshot_id=NEW.candidate_id
 );
 INSERT INTO publication(snapshot_id,manifest,published_at)
 VALUES(NEW.candidate_id,NEW.publication_manifest,strftime('%Y-%m-%dT%H:%M:%fZ','now'));
 UPDATE snapshot SET state='published',
 published_at=(SELECT published_at FROM publication WHERE snapshot_id=NEW.candidate_id)
 WHERE id=NEW.candidate_id;
 UPDATE publication_channel SET active_snapshot=NEW.candidate_id WHERE channel=NEW.channel_name;
END;
COMMIT;
