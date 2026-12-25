-- SPDX-License-Identifier: Apache-2.0
-- Canonical SQLite CX index database. Dedicated service database, not offline shard cache.
PRAGMA foreign_keys=ON;
PRAGMA recursive_triggers=ON;
BEGIN IMMEDIATE;
CREATE TABLE schema_version (
 singleton INTEGER PRIMARY KEY DEFAULT 1 CHECK(singleton=1),
 format TEXT NOT NULL CHECK(format='cx-index-db/1'),
 migration INTEGER NOT NULL CHECK(migration BETWEEN 1 AND 4)
) STRICT;
INSERT INTO schema_version(format,migration) VALUES('cx-index-db/1',1);
-- Coordinate parts store exactly SQLite json_object serialization of known
-- state/value or one of the two tagged absent states. This prevents textual
-- representation variants from defeating UNIQUE identity keys.
CREATE TABLE provider (
    id TEXT COLLATE BINARY PRIMARY KEY CHECK (id <> ''),
    coordinate_rule TEXT NOT NULL CHECK (coordinate_rule <> ''),
    comparator_version TEXT NOT NULL CHECK (comparator_version <> '')
) STRICT;
CREATE TABLE registry (
    id INTEGER PRIMARY KEY,
    provider_id TEXT COLLATE BINARY NOT NULL REFERENCES provider(id),
    registry_key TEXT COLLATE BINARY NOT NULL CHECK (registry_key <> ''),
    origin TEXT NOT NULL,
    UNIQUE(provider_id, registry_key)
) STRICT;
CREATE TABLE package (
    id INTEGER PRIMARY KEY,
    registry_id INTEGER NOT NULL REFERENCES registry(id),
    external_id TEXT COLLATE BINARY NOT NULL UNIQUE CHECK (external_id <> ''),
    namespace TEXT NOT NULL CHECK (CASE WHEN json_valid(namespace) THEN COALESCE(
      namespace IN ('{"state":"unknown"}','{"state":"not-applicable"}') OR
      (json_type(namespace,'$.value')='text' AND
       namespace=json_object('state','known','value',json_extract(namespace,'$.value'))),0) ELSE 0 END),
    canonical_name TEXT COLLATE BINARY NOT NULL CHECK (canonical_name <> ''),
    kind TEXT COLLATE BINARY NOT NULL CHECK (kind <> ''),
    UNIQUE(registry_id, namespace, canonical_name, kind),
    UNIQUE(id, registry_id)
) STRICT;
CREATE TABLE version (
    id INTEGER PRIMARY KEY,
    package_id INTEGER NOT NULL REFERENCES package(id),
    scheme TEXT COLLATE BINARY NOT NULL CHECK (scheme <> ''),
    raw_version TEXT COLLATE BINARY NOT NULL CHECK (raw_version <> ''),
    comparison_family TEXT COLLATE BINARY NOT NULL CHECK (comparison_family <> ''),
    UNIQUE(package_id, scheme, raw_version)
    -- Comparison is provider-specific, not SQL lexical version ordering.
) STRICT;
CREATE TABLE revision (
    id INTEGER PRIMARY KEY,
    version_id INTEGER NOT NULL REFERENCES version(id),
    revision_kind TEXT COLLATE BINARY NOT NULL CHECK (revision_kind <> ''),
    raw_revision TEXT NOT NULL CHECK (CASE WHEN json_valid(raw_revision) THEN COALESCE(
      raw_revision IN ('{"state":"unknown"}','{"state":"not-applicable"}') OR
      (json_type(raw_revision,'$.value')='text' AND
       raw_revision=json_object('state','known','value',json_extract(raw_revision,'$.value'))),0) ELSE 0 END),
    provider_order INTEGER CHECK (provider_order >= 0),
    UNIQUE(version_id, revision_kind, raw_revision)
) STRICT;
CREATE TABLE variant (
    id INTEGER PRIMARY KEY,
    revision_id INTEGER NOT NULL REFERENCES revision(id),
    variant_kind TEXT COLLATE BINARY NOT NULL CHECK (variant_kind <> ''),
    exact_variant_key TEXT NOT NULL CHECK (CASE WHEN json_valid(exact_variant_key) THEN COALESCE(
      exact_variant_key IN ('{"state":"unknown"}','{"state":"not-applicable"}') OR
      (json_type(exact_variant_key,'$.value')='text' AND
       exact_variant_key=json_object('state','known','value',json_extract(exact_variant_key,'$.value'))),0) ELSE 0 END),
    os TEXT NOT NULL CHECK (CASE WHEN json_valid(os) THEN COALESCE(
      os IN ('{"state":"unknown"}','{"state":"not-applicable"}') OR
      (json_type(os,'$.value')='text' AND
       os=json_object('state','known','value',json_extract(os,'$.value'))),0) ELSE 0 END),
    arch TEXT NOT NULL CHECK (CASE WHEN json_valid(arch) THEN COALESCE(
      arch IN ('{"state":"unknown"}','{"state":"not-applicable"}') OR
      (json_type(arch,'$.value')='text' AND
       arch=json_object('state','known','value',json_extract(arch,'$.value'))),0) ELSE 0 END),
    abi TEXT NOT NULL CHECK (CASE WHEN json_valid(abi) THEN COALESCE(
      abi IN ('{"state":"unknown"}','{"state":"not-applicable"}') OR
      (json_type(abi,'$.value')='text' AND
       abi=json_object('state','known','value',json_extract(abi,'$.value'))),0) ELSE 0 END),
    settings TEXT NOT NULL DEFAULT '{}' CHECK ((CASE WHEN json_valid(settings) THEN json_type(settings)='object' ELSE 0 END)),
    options TEXT NOT NULL DEFAULT '{}' CHECK ((CASE WHEN json_valid(options) THEN json_type(options)='object' ELSE 0 END)),
    UNIQUE(revision_id, variant_kind, exact_variant_key)
) STRICT;
CREATE TABLE artifact (
    id INTEGER PRIMARY KEY,
    variant_id INTEGER NOT NULL REFERENCES variant(id),
    artifact_kind TEXT COLLATE BINARY NOT NULL CHECK (artifact_kind <> ''),
    artifact_key TEXT NOT NULL CHECK (CASE WHEN json_valid(artifact_key) THEN COALESCE(
      artifact_key IN ('{"state":"unknown"}','{"state":"not-applicable"}') OR
      (json_type(artifact_key,'$.value')='text' AND
       artifact_key=json_object('state','known','value',json_extract(artifact_key,'$.value'))),0) ELSE 0 END),
    package_revision TEXT NOT NULL CHECK (CASE WHEN json_valid(package_revision) THEN COALESCE(
      package_revision IN ('{"state":"unknown"}','{"state":"not-applicable"}') OR
      (json_type(package_revision,'$.value')='text' AND
       package_revision=json_object('state','known','value',json_extract(package_revision,'$.value'))),0) ELSE 0 END),
    build_number INTEGER CHECK (build_number >= 0),
    upstream_locator TEXT,
    supplied_integrity TEXT NOT NULL DEFAULT '{}' CHECK ((CASE WHEN json_valid(supplied_integrity) THEN json_type(supplied_integrity)='object' ELSE 0 END)),
    size_bytes INTEGER CHECK (size_bytes >= 0),
    UNIQUE(variant_id, artifact_kind, artifact_key, package_revision)
) STRICT;
-- A stable existing CX record ID is supplied by the existing normalizer.
-- It may refer to a recipe revision, variant, or concrete artifact.
-- A material locator never authorizes consumption.
CREATE TABLE record_identity (
    stable_id TEXT COLLATE BINARY PRIMARY KEY CHECK (stable_id <> ''),
    registry_id INTEGER NOT NULL REFERENCES registry(id),
    revision_id INTEGER NOT NULL REFERENCES revision(id),
    variant_id INTEGER REFERENCES variant(id),
    artifact_id INTEGER REFERENCES artifact(id),
    CHECK (artifact_id IS NULL OR variant_id IS NOT NULL),
    UNIQUE(stable_id,registry_id)
) STRICT;

-- Enforce coherent ancestry on every write, not merely existence of each FK.
CREATE TRIGGER record_identity_ancestry_insert BEFORE INSERT ON record_identity
WHEN NOT EXISTS (SELECT 1 FROM revision r JOIN version v ON v.id=r.version_id
 JOIN package p ON p.id=v.package_id WHERE r.id=NEW.revision_id AND p.registry_id=NEW.registry_id)
 OR (NEW.variant_id IS NOT NULL AND NOT EXISTS
 (SELECT 1 FROM variant v WHERE v.id=NEW.variant_id AND v.revision_id=NEW.revision_id))
 OR (NEW.artifact_id IS NOT NULL AND NOT EXISTS
 (SELECT 1 FROM artifact a WHERE a.id=NEW.artifact_id AND a.variant_id=NEW.variant_id))
BEGIN SELECT RAISE(ABORT,'inconsistent record ancestry'); END;
CREATE TRIGGER record_identity_ancestry_update BEFORE UPDATE ON record_identity
WHEN NOT EXISTS (SELECT 1 FROM revision r JOIN version v ON v.id=r.version_id
 JOIN package p ON p.id=v.package_id WHERE r.id=NEW.revision_id AND p.registry_id=NEW.registry_id)
 OR (NEW.variant_id IS NOT NULL AND NOT EXISTS
 (SELECT 1 FROM variant v WHERE v.id=NEW.variant_id AND v.revision_id=NEW.revision_id))
 OR (NEW.artifact_id IS NOT NULL AND NOT EXISTS
 (SELECT 1 FROM artifact a WHERE a.id=NEW.artifact_id AND a.variant_id=NEW.variant_id))
BEGIN SELECT RAISE(ABORT,'inconsistent record ancestry'); END;
CREATE TABLE source_checkpoint (
    id INTEGER PRIMARY KEY,
    registry_id INTEGER NOT NULL REFERENCES registry(id),
    scope_key TEXT COLLATE BINARY NOT NULL CHECK (scope_key <> ''),
    upstream_token TEXT COLLATE BINARY NOT NULL CHECK (upstream_token <> ''),
    collector_version TEXT NOT NULL CHECK (collector_version <> ''),
    source_schema TEXT NOT NULL CHECK (source_schema <> ''),
    observed_at TEXT NOT NULL CHECK(julianday(observed_at) IS NOT NULL),
    upstream_event_at TEXT CHECK(upstream_event_at IS NULL OR julianday(upstream_event_at) IS NOT NULL),
    UNIQUE(registry_id, scope_key, upstream_token, collector_version, source_schema),
    UNIQUE(id,registry_id,scope_key)
) STRICT;
CREATE TABLE raw_document (
    id INTEGER PRIMARY KEY,
    checkpoint_id INTEGER NOT NULL REFERENCES source_checkpoint(id),
    locator TEXT COLLATE BINARY NOT NULL CHECK (locator <> ''),
    media_type TEXT NOT NULL CHECK (media_type <> ''),
    payload BLOB,
    payload_ref TEXT,
    supplied_integrity TEXT NOT NULL DEFAULT '{}' CHECK ((CASE WHEN json_valid(supplied_integrity) THEN json_type(supplied_integrity)='object' ELSE 0 END)),
    CHECK ((payload IS NULL) <> (payload_ref IS NULL)),
    CHECK (payload_ref IS NULL OR payload_ref <> ''),
    UNIQUE(checkpoint_id,locator),
    UNIQUE(id,checkpoint_id)
) STRICT;
CREATE TABLE observation (
    id INTEGER PRIMARY KEY,
    checkpoint_id INTEGER NOT NULL,
    registry_id INTEGER NOT NULL,
    scope_key TEXT COLLATE BINARY NOT NULL,
    stable_id TEXT COLLATE BINARY NOT NULL,
    document_id INTEGER NOT NULL,
    ordinal INTEGER NOT NULL CHECK (ordinal >= 0),
    normalized TEXT NOT NULL CHECK ((CASE WHEN json_valid(normalized) THEN json_type(normalized)='object' ELSE 0 END)),
    observed_at TEXT NOT NULL CHECK(julianday(observed_at) IS NOT NULL),
    FOREIGN KEY(checkpoint_id,registry_id,scope_key) REFERENCES source_checkpoint(id,registry_id,scope_key),
    FOREIGN KEY(document_id,checkpoint_id) REFERENCES raw_document(id,checkpoint_id),
    FOREIGN KEY(stable_id,registry_id) REFERENCES record_identity(stable_id,registry_id),
    UNIQUE(document_id,ordinal),
    UNIQUE(id,stable_id,registry_id,scope_key)
) STRICT;
CREATE TABLE coverage (
    checkpoint_id INTEGER NOT NULL REFERENCES source_checkpoint(id),
    dimension TEXT NOT NULL CHECK (dimension IN ('current','history','target')),
    status TEXT NOT NULL CHECK (status IN ('complete','partial','blocked','failed','unknown')),
    boundary TEXT NOT NULL CHECK ((CASE WHEN json_valid(boundary) THEN json_type(boundary)='object' ELSE 0 END)),
    observed_count INTEGER NOT NULL CHECK (observed_count >= 0),
    issue TEXT,
    PRIMARY KEY(checkpoint_id,dimension)
) STRICT;
CREATE TABLE snapshot (
    id TEXT COLLATE BINARY PRIMARY KEY CHECK (id <> ''),
    parent_id TEXT COLLATE BINARY REFERENCES snapshot(id),
    state TEXT NOT NULL DEFAULT 'staging' CHECK (state IN ('staging','ready','published','failed')),
    created_at TEXT NOT NULL CHECK(julianday(created_at) IS NOT NULL),
    published_at TEXT CHECK(published_at IS NULL OR julianday(published_at) IS NOT NULL),
    CHECK (parent_id IS NULL OR parent_id <> id),
    CHECK ((state='published') = (published_at IS NOT NULL))
) STRICT;
CREATE TABLE snapshot_scope (
    snapshot_id TEXT COLLATE BINARY NOT NULL REFERENCES snapshot(id),
    registry_id INTEGER NOT NULL,
    scope_key TEXT COLLATE BINARY NOT NULL,
    checkpoint_id INTEGER NOT NULL,
    FOREIGN KEY(checkpoint_id,registry_id,scope_key) REFERENCES source_checkpoint(id,registry_id,scope_key),
    PRIMARY KEY(snapshot_id,registry_id,scope_key)
) STRICT;
CREATE TABLE snapshot_record (
    snapshot_id TEXT COLLATE BINARY NOT NULL,
    registry_id INTEGER NOT NULL,
    scope_key TEXT COLLATE BINARY NOT NULL,
    stable_id TEXT COLLATE BINARY NOT NULL,
    observation_id INTEGER NOT NULL,
    availability TEXT NOT NULL CHECK (availability IN ('observed','not-observed','removed','yanked','withdrawn','unknown')),
    capability TEXT NOT NULL DEFAULT 'metadata-only' CHECK (capability IN ('metadata-only','source','binary','unknown')),
    PRIMARY KEY(snapshot_id,stable_id,scope_key),
    FOREIGN KEY(snapshot_id,registry_id,scope_key) REFERENCES snapshot_scope(snapshot_id,registry_id,scope_key),
    FOREIGN KEY(observation_id,stable_id,registry_id,scope_key) REFERENCES observation(id,stable_id,registry_id,scope_key)
    -- This is a staging/identity foundation; publication coordination,
    -- immutable published rows, effective deltas and authorization follow.
) STRICT;

COMMIT;
