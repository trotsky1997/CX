-- SPDX-License-Identifier: Apache-2.0
-- Observation-owned feature, component and dependency declarations.
BEGIN;
SET LOCAL search_path = cx_index, pg_catalog;
ALTER TABLE schema_version DROP CONSTRAINT schema_version_migration_check;
ALTER TABLE schema_version ADD CHECK (migration BETWEEN 1 AND 3);
UPDATE schema_version SET migration=3;

CREATE TABLE feature (
    observation_id bigint NOT NULL REFERENCES observation(id),
    name text COLLATE "C" NOT NULL CHECK(name <> ''),
    default_state text NOT NULL CHECK(default_state IN ('enabled','disabled','unknown','not-applicable')),
    raw jsonb NOT NULL CHECK(jsonb_typeof(raw)='object'),
    PRIMARY KEY(observation_id,name)
);
CREATE TABLE component (
    observation_id bigint NOT NULL REFERENCES observation(id),
    name text COLLATE "C" NOT NULL CHECK(name <> ''),
    kind jsonb NOT NULL CHECK(coordinate_part(kind)),
    raw jsonb NOT NULL CHECK(jsonb_typeof(raw)='object'),
    PRIMARY KEY(observation_id,name)
);
CREATE TABLE dependency_clause (
    observation_id bigint NOT NULL REFERENCES observation(id),
    ordinal bigint NOT NULL CHECK(ordinal >= 0),
    owner_feature text COLLATE "C",
    owner_component text COLLATE "C",
    group_kind text NOT NULL CHECK(group_kind IN ('all','any','unknown')),
    role text NOT NULL CHECK(role IN ('build','host','target','run','test','optional','unknown')),
    raw_role jsonb NOT NULL CHECK(coordinate_part(raw_role)),
    condition_raw jsonb NOT NULL CHECK(coordinate_part(condition_raw)),
    condition_ast jsonb CHECK(condition_ast IS NULL OR jsonb_typeof(condition_ast)='object'),
    condition_state text NOT NULL CHECK(condition_state IN ('unconditional','represented','unknown')),
    CHECK ((condition_state='represented')=(condition_ast IS NOT NULL)),
    FOREIGN KEY(observation_id,owner_feature) REFERENCES feature(observation_id,name),
    FOREIGN KEY(observation_id,owner_component) REFERENCES component(observation_id,name),
    PRIMARY KEY(observation_id,ordinal)
);
CREATE TABLE dependency_member (
    observation_id bigint NOT NULL,
    clause_ordinal bigint NOT NULL,
    ordinal bigint NOT NULL CHECK(ordinal >= 0),
    target_coordinate jsonb NOT NULL CHECK(jsonb_typeof(target_coordinate)='object'),
    raw_constraint jsonb NOT NULL CHECK(coordinate_part(raw_constraint)),
    comparison_scheme jsonb NOT NULL CHECK(coordinate_part(comparison_scheme)),
    default_feature_state text NOT NULL CHECK(default_feature_state IN ('enabled','disabled','unknown','not-applicable')),
    feature_intent jsonb NOT NULL CHECK(jsonb_typeof(feature_intent)='array'),
    -- An explicitly asserted source binding may identify an exact package.
    -- It is NOT a resolution result or material authorization.
    target_registry_id bigint REFERENCES registry(id),
    source_target_package_id bigint,
    source_target_state text NOT NULL CHECK(source_target_state IN ('explicit-coordinate','unresolved','ambiguous','unknown')),
    CHECK ((source_target_state='explicit-coordinate')=(source_target_package_id IS NOT NULL)),
    CHECK (source_target_package_id IS NULL OR target_registry_id IS NOT NULL),
    FOREIGN KEY(source_target_package_id,target_registry_id) REFERENCES package(id,registry_id),
    FOREIGN KEY(observation_id,clause_ordinal) REFERENCES dependency_clause(observation_id,ordinal),
    PRIMARY KEY(observation_id,clause_ordinal,ordinal)
);

-- These rows inherit the immutable evidence boundary from the observation.
-- A later checkpoint gets new declarations rather than editing history.
CREATE FUNCTION dependency_fact_insert_guard() RETURNS trigger LANGUAGE plpgsql
SET search_path = cx_index, pg_catalog AS $$
DECLARE is_sealed boolean;
BEGIN
    SELECT c.sealed INTO STRICT is_sealed FROM observation o
      JOIN source_checkpoint c ON c.id=o.checkpoint_id
      WHERE o.id=NEW.observation_id FOR SHARE OF c;
    IF is_sealed THEN
        RAISE EXCEPTION 'catalog dependency evidence checkpoint is sealed' USING ERRCODE='55000';
    END IF;
    RETURN NEW;
END;
$$;
CREATE TRIGGER feature_insert_guard BEFORE INSERT ON feature FOR EACH ROW EXECUTE FUNCTION dependency_fact_insert_guard();
CREATE TRIGGER component_insert_guard BEFORE INSERT ON component FOR EACH ROW EXECUTE FUNCTION dependency_fact_insert_guard();
CREATE TRIGGER clause_insert_guard BEFORE INSERT ON dependency_clause FOR EACH ROW EXECUTE FUNCTION dependency_fact_insert_guard();
CREATE TRIGGER member_insert_guard BEFORE INSERT ON dependency_member FOR EACH ROW EXECUTE FUNCTION dependency_fact_insert_guard();
CREATE TRIGGER feature_append_only BEFORE UPDATE OR DELETE ON feature FOR EACH ROW EXECUTE FUNCTION reject_fact_mutation();
CREATE TRIGGER component_append_only BEFORE UPDATE OR DELETE ON component FOR EACH ROW EXECUTE FUNCTION reject_fact_mutation();
CREATE TRIGGER clause_append_only BEFORE UPDATE OR DELETE ON dependency_clause FOR EACH ROW EXECUTE FUNCTION reject_fact_mutation();
CREATE TRIGGER member_append_only BEFORE UPDATE OR DELETE ON dependency_member FOR EACH ROW EXECUTE FUNCTION reject_fact_mutation();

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
JOIN snapshot_record sr ON sr.snapshot_id=pub.snapshot_id
JOIN dependency_clause d ON d.observation_id=sr.observation_id
JOIN dependency_member m ON m.observation_id=d.observation_id AND m.clause_ordinal=d.ordinal;
COMMIT;
