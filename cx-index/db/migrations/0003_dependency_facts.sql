-- SPDX-License-Identifier: Apache-2.0
-- SQLite observation-owned feature/component/dependency facts.
PRAGMA foreign_keys=ON;
PRAGMA recursive_triggers=ON;
BEGIN IMMEDIATE;
CREATE TEMP TABLE _migration_guard (version INTEGER NOT NULL CHECK(version=2)) STRICT;
INSERT INTO _migration_guard VALUES((SELECT migration FROM schema_version WHERE singleton=1));
DROP TABLE _migration_guard;
UPDATE schema_version SET migration=3 WHERE singleton=1;
CREATE TABLE feature (
    observation_id INTEGER NOT NULL REFERENCES observation(id),
    name TEXT COLLATE BINARY NOT NULL CHECK(name <> ''),
    default_state TEXT NOT NULL CHECK(default_state IN ('enabled','disabled','unknown','not-applicable')),
    raw TEXT NOT NULL CHECK((CASE WHEN json_valid(raw) THEN json_type(raw)='object' ELSE 0 END)),
    PRIMARY KEY(observation_id,name)
) STRICT;
CREATE TABLE component (
    observation_id INTEGER NOT NULL REFERENCES observation(id),
    name TEXT COLLATE BINARY NOT NULL CHECK(name <> ''),
    kind TEXT NOT NULL CHECK (CASE WHEN json_valid(kind) THEN COALESCE(
      kind IN ('{"state":"unknown"}','{"state":"not-applicable"}') OR
      (json_type(kind,'$.value')='text' AND
       kind=json_object('state','known','value',json_extract(kind,'$.value'))),0) ELSE 0 END),
    raw TEXT NOT NULL CHECK((CASE WHEN json_valid(raw) THEN json_type(raw)='object' ELSE 0 END)),
    PRIMARY KEY(observation_id,name)
) STRICT;
CREATE TABLE dependency_clause (
    observation_id INTEGER NOT NULL REFERENCES observation(id),
    ordinal INTEGER NOT NULL CHECK(ordinal >= 0),
    owner_feature TEXT COLLATE BINARY,
    owner_component TEXT COLLATE BINARY,
    group_kind TEXT NOT NULL CHECK(group_kind IN ('all','any','unknown')),
    role TEXT NOT NULL CHECK(role IN ('build','host','target','run','test','optional','unknown')),
    raw_role TEXT NOT NULL CHECK (CASE WHEN json_valid(raw_role) THEN COALESCE(
      raw_role IN ('{"state":"unknown"}','{"state":"not-applicable"}') OR
      (json_type(raw_role,'$.value')='text' AND
       raw_role=json_object('state','known','value',json_extract(raw_role,'$.value'))),0) ELSE 0 END),
    condition_raw TEXT NOT NULL CHECK (CASE WHEN json_valid(condition_raw) THEN COALESCE(
      condition_raw IN ('{"state":"unknown"}','{"state":"not-applicable"}') OR
      (json_type(condition_raw,'$.value')='text' AND
       condition_raw=json_object('state','known','value',json_extract(condition_raw,'$.value'))),0) ELSE 0 END),
    condition_ast TEXT CHECK(condition_ast IS NULL OR (CASE WHEN json_valid(condition_ast) THEN json_type(condition_ast)='object' ELSE 0 END)),
    condition_state TEXT NOT NULL CHECK(condition_state IN ('unconditional','represented','unknown')),
    CHECK ((condition_state='represented')=(condition_ast IS NOT NULL)),
    FOREIGN KEY(observation_id,owner_feature) REFERENCES feature(observation_id,name),
    FOREIGN KEY(observation_id,owner_component) REFERENCES component(observation_id,name),
    PRIMARY KEY(observation_id,ordinal)
) STRICT;
CREATE TABLE dependency_member (
    observation_id INTEGER NOT NULL,
    clause_ordinal INTEGER NOT NULL,
    ordinal INTEGER NOT NULL CHECK(ordinal >= 0),
    target_coordinate TEXT NOT NULL CHECK((CASE WHEN json_valid(target_coordinate) THEN json_type(target_coordinate)='object' ELSE 0 END)),
    raw_constraint TEXT NOT NULL CHECK (CASE WHEN json_valid(raw_constraint) THEN COALESCE(
      raw_constraint IN ('{"state":"unknown"}','{"state":"not-applicable"}') OR
      (json_type(raw_constraint,'$.value')='text' AND
       raw_constraint=json_object('state','known','value',json_extract(raw_constraint,'$.value'))),0) ELSE 0 END),
    comparison_scheme TEXT NOT NULL CHECK (CASE WHEN json_valid(comparison_scheme) THEN COALESCE(
      comparison_scheme IN ('{"state":"unknown"}','{"state":"not-applicable"}') OR
      (json_type(comparison_scheme,'$.value')='text' AND
       comparison_scheme=json_object('state','known','value',json_extract(comparison_scheme,'$.value'))),0) ELSE 0 END),
    default_feature_state TEXT NOT NULL CHECK(default_feature_state IN ('enabled','disabled','unknown','not-applicable')),
    feature_intent TEXT NOT NULL CHECK((CASE WHEN json_valid(feature_intent) THEN json_type(feature_intent)='array' ELSE 0 END)),
    -- An explicitly asserted source binding may identify an exact package.
    -- It is NOT a resolution result or material authorization.
    target_registry_id INTEGER REFERENCES registry(id),
    source_target_package_id INTEGER,
    source_target_state TEXT NOT NULL CHECK(source_target_state IN ('explicit-coordinate','unresolved','ambiguous','unknown')),
    CHECK ((source_target_state='explicit-coordinate')=(source_target_package_id IS NOT NULL)),
    CHECK (source_target_package_id IS NULL OR target_registry_id IS NOT NULL),
    FOREIGN KEY(source_target_package_id,target_registry_id) REFERENCES package(id,registry_id),
    FOREIGN KEY(observation_id,clause_ordinal) REFERENCES dependency_clause(observation_id,ordinal),
    PRIMARY KEY(observation_id,clause_ordinal,ordinal)
) STRICT;

CREATE TRIGGER feature_insert_guard BEFORE INSERT ON feature
WHEN (SELECT c.sealed FROM observation o JOIN source_checkpoint c ON c.id=o.checkpoint_id
 WHERE o.id=NEW.observation_id)=1
BEGIN SELECT RAISE(ABORT,'catalog dependency evidence checkpoint is sealed'); END;
CREATE TRIGGER feature_append_only_update BEFORE UPDATE ON feature
BEGIN SELECT RAISE(ABORT,'catalog fact is append-only'); END;
CREATE TRIGGER feature_append_only_delete BEFORE DELETE ON feature
BEGIN SELECT RAISE(ABORT,'catalog fact is append-only'); END;
CREATE TRIGGER component_insert_guard BEFORE INSERT ON component
WHEN (SELECT c.sealed FROM observation o JOIN source_checkpoint c ON c.id=o.checkpoint_id
 WHERE o.id=NEW.observation_id)=1
BEGIN SELECT RAISE(ABORT,'catalog dependency evidence checkpoint is sealed'); END;
CREATE TRIGGER component_append_only_update BEFORE UPDATE ON component
BEGIN SELECT RAISE(ABORT,'catalog fact is append-only'); END;
CREATE TRIGGER component_append_only_delete BEFORE DELETE ON component
BEGIN SELECT RAISE(ABORT,'catalog fact is append-only'); END;
CREATE TRIGGER dependency_clause_insert_guard BEFORE INSERT ON dependency_clause
WHEN (SELECT c.sealed FROM observation o JOIN source_checkpoint c ON c.id=o.checkpoint_id
 WHERE o.id=NEW.observation_id)=1
BEGIN SELECT RAISE(ABORT,'catalog dependency evidence checkpoint is sealed'); END;
CREATE TRIGGER dependency_clause_append_only_update BEFORE UPDATE ON dependency_clause
BEGIN SELECT RAISE(ABORT,'catalog fact is append-only'); END;
CREATE TRIGGER dependency_clause_append_only_delete BEFORE DELETE ON dependency_clause
BEGIN SELECT RAISE(ABORT,'catalog fact is append-only'); END;
CREATE TRIGGER dependency_member_insert_guard BEFORE INSERT ON dependency_member
WHEN (SELECT c.sealed FROM observation o JOIN source_checkpoint c ON c.id=o.checkpoint_id
 WHERE o.id=NEW.observation_id)=1
BEGIN SELECT RAISE(ABORT,'catalog dependency evidence checkpoint is sealed'); END;
CREATE TRIGGER dependency_member_append_only_update BEFORE UPDATE ON dependency_member
BEGIN SELECT RAISE(ABORT,'catalog fact is append-only'); END;
CREATE TRIGGER dependency_member_append_only_delete BEFORE DELETE ON dependency_member
BEGIN SELECT RAISE(ABORT,'catalog fact is append-only'); END;
-- Read projection is deliberately publication-bound and only describes source
-- evidence. A resolver must separately evaluate conditions/alternatives and
-- derive snapshot-local choices without claiming name-only compatibility.
CREATE VIEW published_dependency_facts AS
SELECT sr.snapshot_id,sr.stable_id,sr.scope_key,sr.availability,sr.capability,
       d.observation_id,d.ordinal AS clause_ordinal,d.owner_feature,d.owner_component,
       d.group_kind,d.role,d.raw_role,d.condition_raw,d.condition_ast,d.condition_state,
       m.ordinal AS member_ordinal,m.target_coordinate,m.raw_constraint,m.comparison_scheme,
       m.default_feature_state,m.feature_intent,m.target_registry_id,m.source_target_package_id,
       m.source_target_state
FROM publication pub
JOIN snapshot s ON s.id=pub.snapshot_id AND s.state='published'
JOIN snapshot_record sr ON sr.snapshot_id=pub.snapshot_id
JOIN dependency_clause d ON d.observation_id=sr.observation_id
JOIN dependency_member m ON m.observation_id=d.observation_id AND m.clause_ordinal=d.ordinal;
COMMIT;
