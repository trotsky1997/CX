-- SPDX-License-Identifier: Apache-2.0
-- Transactional publication foundation, after 0001_catalog_identity.sql.
BEGIN;
SET LOCAL search_path = cx_index, pg_catalog;
ALTER TABLE schema_version DROP CONSTRAINT schema_version_migration_check;
ALTER TABLE schema_version ADD CHECK (migration BETWEEN 1 AND 2);
UPDATE schema_version SET migration=2;
ALTER TABLE source_checkpoint ADD COLUMN sealed boolean NOT NULL DEFAULT false;

-- Facts and normalized identity are append-only. New observations carry
-- changed source metadata; they do not rewrite old snapshot evidence.
CREATE FUNCTION reject_fact_mutation() RETURNS trigger LANGUAGE plpgsql AS $$
BEGIN
    RAISE EXCEPTION 'published catalog fact is append-only' USING ERRCODE='55000';
END;
$$;
CREATE TRIGGER provider_append_only BEFORE UPDATE OR DELETE ON provider FOR EACH ROW EXECUTE FUNCTION reject_fact_mutation();
CREATE TRIGGER registry_append_only BEFORE UPDATE OR DELETE ON registry FOR EACH ROW EXECUTE FUNCTION reject_fact_mutation();
CREATE TRIGGER package_append_only BEFORE UPDATE OR DELETE ON package FOR EACH ROW EXECUTE FUNCTION reject_fact_mutation();
CREATE TRIGGER version_append_only BEFORE UPDATE OR DELETE ON version FOR EACH ROW EXECUTE FUNCTION reject_fact_mutation();
CREATE TRIGGER revision_append_only BEFORE UPDATE OR DELETE ON revision FOR EACH ROW EXECUTE FUNCTION reject_fact_mutation();
CREATE TRIGGER variant_append_only BEFORE UPDATE OR DELETE ON variant FOR EACH ROW EXECUTE FUNCTION reject_fact_mutation();
CREATE TRIGGER artifact_append_only BEFORE UPDATE OR DELETE ON artifact FOR EACH ROW EXECUTE FUNCTION reject_fact_mutation();
CREATE TRIGGER record_identity_append_only BEFORE UPDATE OR DELETE ON record_identity FOR EACH ROW EXECUTE FUNCTION reject_fact_mutation();
CREATE TRIGGER raw_document_append_only BEFORE UPDATE OR DELETE ON raw_document FOR EACH ROW EXECUTE FUNCTION reject_fact_mutation();
CREATE TRIGGER observation_append_only BEFORE UPDATE OR DELETE ON observation FOR EACH ROW EXECUTE FUNCTION reject_fact_mutation();
CREATE TRIGGER coverage_append_only BEFORE UPDATE OR DELETE ON coverage FOR EACH ROW EXECUTE FUNCTION reject_fact_mutation();

CREATE FUNCTION checkpoint_seal_guard() RETURNS trigger LANGUAGE plpgsql AS $$
BEGIN
    IF TG_OP='DELETE' THEN
        RAISE EXCEPTION 'catalog checkpoint is append-only' USING ERRCODE='55000';
    END IF;
    IF OLD.sealed OR NOT NEW.sealed OR
       (to_jsonb(OLD)-'sealed') IS DISTINCT FROM (to_jsonb(NEW)-'sealed') THEN
        RAISE EXCEPTION 'catalog checkpoint may only be sealed once' USING ERRCODE='55000';
    END IF;
    RETURN NEW;
END;
$$;
CREATE TRIGGER checkpoint_immutable BEFORE UPDATE OR DELETE ON source_checkpoint
FOR EACH ROW EXECUTE FUNCTION checkpoint_seal_guard();

CREATE FUNCTION checkpoint_fact_insert_guard() RETURNS trigger LANGUAGE plpgsql
SET search_path = cx_index, pg_catalog AS $$
DECLARE is_sealed boolean;
BEGIN
    SELECT sealed INTO STRICT is_sealed FROM source_checkpoint
       WHERE id=NEW.checkpoint_id FOR SHARE;
    IF is_sealed THEN RAISE EXCEPTION 'catalog checkpoint is sealed' USING ERRCODE='55000'; END IF;
    RETURN NEW;
END;
$$;
CREATE TRIGGER document_checkpoint_guard BEFORE INSERT ON raw_document FOR EACH ROW EXECUTE FUNCTION checkpoint_fact_insert_guard();
CREATE TRIGGER observation_checkpoint_guard BEFORE INSERT ON observation FOR EACH ROW EXECUTE FUNCTION checkpoint_fact_insert_guard();
CREATE TRIGGER coverage_checkpoint_guard BEFORE INSERT ON coverage FOR EACH ROW EXECUTE FUNCTION checkpoint_fact_insert_guard();

CREATE FUNCTION snapshot_state_guard() RETURNS trigger LANGUAGE plpgsql AS $$
BEGIN
    IF TG_OP='INSERT' THEN
        IF NEW.state <> 'staging' THEN RAISE EXCEPTION 'snapshot must start staging' USING ERRCODE='55000'; END IF;
        RETURN NEW;
    END IF;
    IF TG_OP='DELETE' THEN
        IF OLD.state='staging' OR OLD.state='failed' THEN RETURN OLD; END IF;
        RAISE EXCEPTION 'ready/published snapshot is immutable' USING ERRCODE='55000';
    END IF;
    IF NEW.id<>OLD.id OR NEW.parent_id IS DISTINCT FROM OLD.parent_id OR NEW.created_at<>OLD.created_at
       OR NOT ((OLD.state='staging' AND NEW.state IN ('ready','failed'))
               OR (OLD.state='ready' AND NEW.state IN ('published','failed'))) THEN
        RAISE EXCEPTION 'invalid snapshot transition' USING ERRCODE='55000';
    END IF;
    RETURN NEW;
END;
$$;
CREATE TRIGGER snapshot_transition BEFORE INSERT OR UPDATE OR DELETE ON snapshot
FOR EACH ROW EXECUTE FUNCTION snapshot_state_guard();

CREATE TABLE change_event (
    snapshot_id text COLLATE "C" NOT NULL,
    registry_id bigint NOT NULL,
    scope_key text COLLATE "C" NOT NULL,
    stable_id text COLLATE "C" NOT NULL,
    event_kind text NOT NULL CHECK(event_kind IN ('add','update','remove','yank','withdraw','restore')),
    evidence_kind text NOT NULL CHECK(evidence_kind IN ('explicit-upstream','complete-comparable-scope','observation')),
    evidence_checkpoint bigint NOT NULL,
    evidence_dimension text NOT NULL,
    reason text NOT NULL CHECK(reason <> ''),
    PRIMARY KEY(snapshot_id,registry_id,scope_key,stable_id,event_kind),
    FOREIGN KEY(snapshot_id,registry_id,scope_key) REFERENCES snapshot_scope(snapshot_id,registry_id,scope_key),
    FOREIGN KEY(stable_id,registry_id) REFERENCES record_identity(stable_id,registry_id),
    FOREIGN KEY(evidence_checkpoint,registry_id,scope_key) REFERENCES source_checkpoint(id,registry_id,scope_key),
    FOREIGN KEY(evidence_checkpoint,evidence_dimension) REFERENCES coverage(checkpoint_id,dimension),
    CHECK(event_kind NOT IN ('remove','yank','withdraw') OR
          evidence_kind IN ('explicit-upstream','complete-comparable-scope'))
);

-- Membership and explicit delta evidence may only be edited while staging.
-- FOR SHARE serializes the membership write with the parent's transition
-- (including another connection trying to freeze it ready).
CREATE FUNCTION snapshot_child_guard() RETURNS trigger LANGUAGE plpgsql
SET search_path = cx_index, pg_catalog AS $$
DECLARE sid text; snapshot_state text;
BEGIN
    IF TG_OP='DELETE' THEN sid:=OLD.snapshot_id;
    ELSE
        sid:=NEW.snapshot_id;
        IF TG_OP='UPDATE' AND OLD.snapshot_id<>sid THEN
            RAISE EXCEPTION 'cannot move snapshot row' USING ERRCODE='55000';
        END IF;
    END IF;
    SELECT state INTO STRICT snapshot_state FROM snapshot WHERE id=sid FOR SHARE;
    IF snapshot_state<>'staging' THEN
        RAISE EXCEPTION 'snapshot membership is frozen' USING ERRCODE='55000';
    END IF;
    IF TG_OP='DELETE' THEN RETURN OLD; END IF;
    RETURN NEW;
END;
$$;
CREATE TRIGGER snapshot_scope_guard BEFORE INSERT OR UPDATE OR DELETE ON snapshot_scope FOR EACH ROW EXECUTE FUNCTION snapshot_child_guard();
CREATE TRIGGER snapshot_record_guard BEFORE INSERT OR UPDATE OR DELETE ON snapshot_record FOR EACH ROW EXECUTE FUNCTION snapshot_child_guard();
CREATE TRIGGER change_event_guard BEFORE INSERT OR UPDATE OR DELETE ON change_event FOR EACH ROW EXECUTE FUNCTION snapshot_child_guard();

CREATE TABLE publication (
    snapshot_id text COLLATE "C" PRIMARY KEY REFERENCES snapshot(id),
    manifest jsonb NOT NULL CHECK(jsonb_typeof(manifest)='object'),
    published_at timestamptz NOT NULL,
    CHECK(manifest ->> 'snapshotId' IS NOT DISTINCT FROM snapshot_id)
);
CREATE TRIGGER publication_append_only BEFORE UPDATE OR DELETE ON publication FOR EACH ROW EXECUTE FUNCTION reject_fact_mutation();
CREATE TABLE publication_channel (
    channel text COLLATE "C" PRIMARY KEY CHECK(channel <> ''),
    active_snapshot text COLLATE "C" REFERENCES publication(snapshot_id)
);

-- Trusted local maintenance path. A deployment must separately enforce
-- database roles and API read-only visibility; this function is not an
-- anonymous HTTP operation and does not download or publish external files.
CREATE FUNCTION publish_snapshot(channel_name text, candidate_id text, expected_active text,
                                 publication_manifest jsonb) RETURNS text
LANGUAGE plpgsql SET search_path = cx_index, pg_catalog AS $$
DECLARE active_id text; candidate snapshot%ROWTYPE; stamp timestamptz;
BEGIN
    SELECT active_snapshot INTO STRICT active_id FROM publication_channel
       WHERE channel=channel_name FOR UPDATE;
    IF active_id IS DISTINCT FROM expected_active THEN
        RAISE EXCEPTION 'publication predecessor changed' USING ERRCODE='40001';
    END IF;
    SELECT * INTO STRICT candidate FROM snapshot WHERE id=candidate_id FOR UPDATE;
    IF candidate.state<>'ready' OR candidate.parent_id IS DISTINCT FROM active_id THEN
        RAISE EXCEPTION 'publication candidate not ready or parent differs' USING ERRCODE='55000';
    END IF;
    IF publication_manifest IS NULL OR jsonb_typeof(publication_manifest)<>'object' OR
       publication_manifest ->> 'snapshotId' IS DISTINCT FROM candidate.id THEN
        RAISE EXCEPTION 'publication manifest snapshot mismatch' USING ERRCODE='22023';
    END IF;
    IF NOT EXISTS(SELECT 1 FROM snapshot_scope WHERE snapshot_id=candidate_id) THEN
        RAISE EXCEPTION 'publication requires represented source scope' USING ERRCODE='22023';
    END IF;
    -- Seal every associated evidence checkpoint, including prior observations
    -- and explicit event evidence. Ordered locks avoid opposite scope order.
    PERFORM id FROM source_checkpoint WHERE id IN (
        SELECT checkpoint_id FROM snapshot_scope WHERE snapshot_id=candidate_id
        UNION SELECT o.checkpoint_id FROM snapshot_record sr JOIN observation o ON o.id=sr.observation_id
          WHERE sr.snapshot_id=candidate_id
        UNION SELECT evidence_checkpoint FROM change_event WHERE snapshot_id=candidate_id
    ) ORDER BY id FOR UPDATE;
    IF EXISTS (SELECT 1 FROM snapshot_scope s WHERE s.snapshot_id=candidate_id
      AND (SELECT count(*) FROM coverage c WHERE c.checkpoint_id=s.checkpoint_id)<>3) THEN
        RAISE EXCEPTION 'publication scope needs current history target coverage' USING ERRCODE='22023';
    END IF;
    IF EXISTS (SELECT 1 FROM change_event e JOIN coverage c
        ON c.checkpoint_id=e.evidence_checkpoint AND c.dimension=e.evidence_dimension
        WHERE e.snapshot_id=candidate_id AND e.evidence_kind='complete-comparable-scope'
          AND c.status<>'complete') THEN
        RAISE EXCEPTION 'partial evidence cannot infer removal/change' USING ERRCODE='22023';
    END IF;
    UPDATE source_checkpoint SET sealed=true WHERE NOT sealed AND id IN (
        SELECT checkpoint_id FROM snapshot_scope WHERE snapshot_id=candidate_id
        UNION SELECT o.checkpoint_id FROM snapshot_record sr JOIN observation o ON o.id=sr.observation_id
          WHERE sr.snapshot_id=candidate_id
        UNION SELECT evidence_checkpoint FROM change_event WHERE snapshot_id=candidate_id
    );
    stamp:=clock_timestamp();
    INSERT INTO publication(snapshot_id,manifest,published_at)
     VALUES(candidate_id,publication_manifest,stamp);
    UPDATE snapshot SET state='published',published_at=stamp WHERE id=candidate_id;
    UPDATE publication_channel SET active_snapshot=candidate_id WHERE channel=channel_name;
    RETURN candidate_id;
END;
$$;
REVOKE EXECUTE ON FUNCTION publish_snapshot(text,text,text,jsonb) FROM PUBLIC;
COMMIT;
