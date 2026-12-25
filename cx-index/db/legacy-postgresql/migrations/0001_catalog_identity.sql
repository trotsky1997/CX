-- SPDX-License-Identifier: Apache-2.0
-- CX index canonical PostgreSQL schema. Apply once in a dedicated database,
-- using a migration owner; this is not a production deployment script.
BEGIN;
CREATE SCHEMA cx_index;
SET LOCAL search_path = cx_index, pg_catalog;

CREATE TABLE schema_version (
    singleton boolean PRIMARY KEY DEFAULT true CHECK (singleton),
    format text NOT NULL CHECK (format = 'cx-index-db/1'),
    migration integer NOT NULL CHECK (migration = 1)
);
INSERT INTO schema_version(format,migration) VALUES ('cx-index-db/1',1);

-- Presence tags distinguish genuinely unknown, not applicable, and an
-- exact (possibly empty) supplied value. Identity keys use this shape,
-- never SQL NULL, implicit casefolding, or a fabricated sentinel value.
CREATE FUNCTION coordinate_part(value jsonb) RETURNS boolean
LANGUAGE sql IMMUTABLE STRICT PARALLEL SAFE AS $$
    SELECT CASE
        WHEN value = '{"state":"unknown"}'::jsonb
          OR value = '{"state":"not-applicable"}'::jsonb THEN true
        WHEN jsonb_typeof(value) = 'object'
          AND value ->> 'state' = 'known'
          AND jsonb_typeof(value -> 'value') = 'string'
          AND value = jsonb_build_object('state','known','value',value -> 'value')
        THEN true
        ELSE false
    END
$$;
CREATE TABLE provider (
    id text COLLATE "C" PRIMARY KEY CHECK (id <> ''),
    coordinate_rule text NOT NULL CHECK (coordinate_rule <> ''),
    comparator_version text NOT NULL CHECK (comparator_version <> '')
);
CREATE TABLE registry (
    id bigint GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
    provider_id text COLLATE "C" NOT NULL REFERENCES provider(id),
    registry_key text COLLATE "C" NOT NULL CHECK (registry_key <> ''),
    origin text NOT NULL,
    UNIQUE(provider_id, registry_key)
);
CREATE TABLE package (
    id bigint GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
    registry_id bigint NOT NULL REFERENCES registry(id),
    external_id text COLLATE "C" NOT NULL UNIQUE CHECK (external_id <> ''),
    namespace jsonb NOT NULL CHECK (coordinate_part(namespace)),
    canonical_name text COLLATE "C" NOT NULL CHECK (canonical_name <> ''),
    kind text COLLATE "C" NOT NULL CHECK (kind <> ''),
    UNIQUE(registry_id, namespace, canonical_name, kind),
    UNIQUE(id, registry_id)
);
CREATE TABLE version (
    id bigint GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
    package_id bigint NOT NULL REFERENCES package(id),
    scheme text COLLATE "C" NOT NULL CHECK (scheme <> ''),
    raw_version text COLLATE "C" NOT NULL CHECK (raw_version <> ''),
    comparison_family text COLLATE "C" NOT NULL CHECK (comparison_family <> ''),
    UNIQUE(package_id, scheme, raw_version)
    -- Comparison is provider-specific, not SQL lexical version ordering.
);
CREATE TABLE revision (
    id bigint GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
    version_id bigint NOT NULL REFERENCES version(id),
    revision_kind text COLLATE "C" NOT NULL CHECK (revision_kind <> ''),
    raw_revision jsonb NOT NULL CHECK (coordinate_part(raw_revision)),
    provider_order bigint CHECK (provider_order >= 0),
    UNIQUE(version_id, revision_kind, raw_revision)
);
CREATE TABLE variant (
    id bigint GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
    revision_id bigint NOT NULL REFERENCES revision(id),
    variant_kind text COLLATE "C" NOT NULL CHECK (variant_kind <> ''),
    exact_variant_key jsonb NOT NULL CHECK (coordinate_part(exact_variant_key)),
    os jsonb NOT NULL CHECK (coordinate_part(os)),
    arch jsonb NOT NULL CHECK (coordinate_part(arch)),
    abi jsonb NOT NULL CHECK (coordinate_part(abi)),
    settings jsonb NOT NULL DEFAULT '{}'::jsonb CHECK (jsonb_typeof(settings) = 'object'),
    options jsonb NOT NULL DEFAULT '{}'::jsonb CHECK (jsonb_typeof(options) = 'object'),
    UNIQUE(revision_id, variant_kind, exact_variant_key)
);
CREATE TABLE artifact (
    id bigint GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
    variant_id bigint NOT NULL REFERENCES variant(id),
    artifact_kind text COLLATE "C" NOT NULL CHECK (artifact_kind <> ''),
    artifact_key jsonb NOT NULL CHECK (coordinate_part(artifact_key)),
    package_revision jsonb NOT NULL CHECK (coordinate_part(package_revision)),
    build_number bigint CHECK (build_number >= 0),
    upstream_locator text,
    supplied_integrity jsonb NOT NULL DEFAULT '{}'::jsonb CHECK (jsonb_typeof(supplied_integrity) = 'object'),
    size_bytes bigint CHECK (size_bytes >= 0),
    UNIQUE(variant_id, artifact_kind, artifact_key, package_revision)
);
-- A stable existing CX record ID is supplied by the existing normalizer.
-- It may refer to a recipe revision, variant, or concrete artifact.
-- A material locator never authorizes consumption.
CREATE TABLE record_identity (
    stable_id text COLLATE "C" PRIMARY KEY CHECK (stable_id <> ''),
    registry_id bigint NOT NULL REFERENCES registry(id),
    revision_id bigint NOT NULL REFERENCES revision(id),
    variant_id bigint REFERENCES variant(id),
    artifact_id bigint REFERENCES artifact(id),
    CHECK (artifact_id IS NULL OR variant_id IS NOT NULL),
    UNIQUE(stable_id,registry_id)
);
-- Enforce coherent ancestry for any optional record level.
CREATE FUNCTION record_ancestry() RETURNS trigger LANGUAGE plpgsql
SET search_path = cx_index, pg_catalog AS $$
BEGIN
    IF NOT EXISTS (SELECT 1 FROM revision r JOIN version v ON v.id=r.version_id
                   JOIN package p ON p.id=v.package_id
                   WHERE r.id=NEW.revision_id AND p.registry_id=NEW.registry_id)
    OR (NEW.variant_id IS NOT NULL AND NOT EXISTS
        (SELECT 1 FROM variant v WHERE v.id=NEW.variant_id AND v.revision_id=NEW.revision_id))
    OR (NEW.artifact_id IS NOT NULL AND NOT EXISTS
        (SELECT 1 FROM artifact a WHERE a.id=NEW.artifact_id AND a.variant_id=NEW.variant_id))
    THEN RAISE EXCEPTION 'inconsistent record ancestry' USING ERRCODE='23503';
    END IF;
    RETURN NEW;
END;
$$;
CREATE TRIGGER record_identity_ancestry BEFORE INSERT OR UPDATE ON record_identity
FOR EACH ROW EXECUTE FUNCTION record_ancestry();

CREATE TABLE source_checkpoint (
    id bigint GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
    registry_id bigint NOT NULL REFERENCES registry(id),
    scope_key text COLLATE "C" NOT NULL CHECK (scope_key <> ''),
    upstream_token text COLLATE "C" NOT NULL CHECK (upstream_token <> ''),
    collector_version text NOT NULL CHECK (collector_version <> ''),
    source_schema text NOT NULL CHECK (source_schema <> ''),
    observed_at timestamptz NOT NULL,
    upstream_event_at timestamptz,
    UNIQUE(registry_id, scope_key, upstream_token, collector_version, source_schema),
    UNIQUE(id,registry_id,scope_key)
);
CREATE TABLE raw_document (
    id bigint GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
    checkpoint_id bigint NOT NULL REFERENCES source_checkpoint(id),
    locator text COLLATE "C" NOT NULL CHECK (locator <> ''),
    media_type text NOT NULL CHECK (media_type <> ''),
    payload bytea,
    payload_ref text,
    supplied_integrity jsonb NOT NULL DEFAULT '{}'::jsonb CHECK (jsonb_typeof(supplied_integrity) = 'object'),
    CHECK ((payload IS NULL) <> (payload_ref IS NULL)),
    CHECK (payload_ref IS NULL OR payload_ref <> ''),
    UNIQUE(checkpoint_id,locator),
    UNIQUE(id,checkpoint_id)
);
CREATE TABLE observation (
    id bigint GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
    checkpoint_id bigint NOT NULL,
    registry_id bigint NOT NULL,
    scope_key text COLLATE "C" NOT NULL,
    stable_id text COLLATE "C" NOT NULL,
    document_id bigint NOT NULL,
    ordinal bigint NOT NULL CHECK (ordinal >= 0),
    normalized jsonb NOT NULL CHECK (jsonb_typeof(normalized) = 'object'),
    observed_at timestamptz NOT NULL,
    FOREIGN KEY(checkpoint_id,registry_id,scope_key) REFERENCES source_checkpoint(id,registry_id,scope_key),
    FOREIGN KEY(document_id,checkpoint_id) REFERENCES raw_document(id,checkpoint_id),
    FOREIGN KEY(stable_id,registry_id) REFERENCES record_identity(stable_id,registry_id),
    UNIQUE(document_id,ordinal),
    UNIQUE(id,stable_id,registry_id,scope_key)
);
CREATE TABLE coverage (
    checkpoint_id bigint NOT NULL REFERENCES source_checkpoint(id),
    dimension text NOT NULL CHECK (dimension IN ('current','history','target')),
    status text NOT NULL CHECK (status IN ('complete','partial','blocked','failed','unknown')),
    boundary jsonb NOT NULL CHECK (jsonb_typeof(boundary) = 'object'),
    observed_count bigint NOT NULL CHECK (observed_count >= 0),
    issue text,
    PRIMARY KEY(checkpoint_id,dimension)
);
CREATE TABLE snapshot (
    id text COLLATE "C" PRIMARY KEY CHECK (id <> ''),
    parent_id text COLLATE "C" REFERENCES snapshot(id),
    state text NOT NULL DEFAULT 'staging' CHECK (state IN ('staging','ready','published','failed')),
    created_at timestamptz NOT NULL,
    published_at timestamptz,
    CHECK (parent_id IS NULL OR parent_id <> id),
    CHECK ((state='published') = (published_at IS NOT NULL))
);
CREATE TABLE snapshot_scope (
    snapshot_id text COLLATE "C" NOT NULL REFERENCES snapshot(id),
    registry_id bigint NOT NULL,
    scope_key text COLLATE "C" NOT NULL,
    checkpoint_id bigint NOT NULL,
    FOREIGN KEY(checkpoint_id,registry_id,scope_key) REFERENCES source_checkpoint(id,registry_id,scope_key),
    PRIMARY KEY(snapshot_id,registry_id,scope_key)
);
CREATE TABLE snapshot_record (
    snapshot_id text COLLATE "C" NOT NULL,
    registry_id bigint NOT NULL,
    scope_key text COLLATE "C" NOT NULL,
    stable_id text COLLATE "C" NOT NULL,
    observation_id bigint NOT NULL,
    availability text NOT NULL CHECK (availability IN ('observed','not-observed','removed','yanked','withdrawn','unknown')),
    capability text NOT NULL DEFAULT 'metadata-only' CHECK (capability IN ('metadata-only','source','binary','unknown')),
    PRIMARY KEY(snapshot_id,stable_id,scope_key),
    FOREIGN KEY(snapshot_id,registry_id,scope_key) REFERENCES snapshot_scope(snapshot_id,registry_id,scope_key),
    FOREIGN KEY(observation_id,stable_id,registry_id,scope_key) REFERENCES observation(id,stable_id,registry_id,scope_key)
    -- This is a staging/identity foundation; publication coordination,
    -- immutable published rows, effective deltas and authorization follow.
);
COMMIT;
