-- SPDX-License-Identifier: Apache-2.0
BEGIN;
SET LOCAL search_path = cx_index, pg_catalog;
DO $$
DECLARE reg bigint; cp bigint; cp2 bigint; p bigint; v bigint; r bigint;
BEGIN
    INSERT INTO provider VALUES ('fixture','fixture','1');
    INSERT INTO registry(provider_id,registry_key,origin) VALUES ('fixture','local','fixture') RETURNING id INTO reg;
    INSERT INTO package(registry_id,external_id,namespace,canonical_name,kind)
      VALUES(reg,'fixture:p','{"state":"not-applicable"}','p','library') RETURNING id INTO p;
    INSERT INTO version(package_id,scheme,raw_version,comparison_family)
      VALUES(p,'fixture','1','fixture') RETURNING id INTO v;
    INSERT INTO revision(version_id,revision_kind,raw_revision)
      VALUES(v,'fixture','{"state":"unknown"}') RETURNING id INTO r;
    INSERT INTO record_identity VALUES ('fixture:p:1',reg,r,NULL,NULL);
    INSERT INTO source_checkpoint(registry_id,scope_key,upstream_token,collector_version,source_schema,observed_at)
      VALUES(reg,'scope','first','1','fixture',now()) RETURNING id INTO cp;
    INSERT INTO source_checkpoint(registry_id,scope_key,upstream_token,collector_version,source_schema,observed_at)
      VALUES(reg,'scope','second','1','fixture',now()) RETURNING id INTO cp2;
    INSERT INTO coverage VALUES(cp,'current','complete','{}',1,NULL),
      (cp,'history','unknown','{}',0,NULL),(cp,'target','unknown','{}',0,NULL);
    INSERT INTO coverage VALUES(cp2,'current','partial','{}',0,'missing page'),
      (cp2,'history','unknown','{}',0,NULL),(cp2,'target','unknown','{}',0,NULL);
    INSERT INTO publication_channel(channel) VALUES('fixture');
    INSERT INTO snapshot(id,created_at) VALUES('first',now());
    INSERT INTO snapshot_scope VALUES('first',reg,'scope',cp);
    BEGIN
      PERFORM publish_snapshot('fixture','first',NULL,'{"snapshotId":"first"}');
      RAISE EXCEPTION 'staging publication accepted';
    EXCEPTION WHEN object_not_in_prerequisite_state THEN NULL; END;
    UPDATE snapshot SET state='ready' WHERE id='first';
    BEGIN
      PERFORM publish_snapshot('fixture','first',NULL,'{"snapshotId":"different"}');
      RAISE EXCEPTION 'mistyped manifest accepted';
    EXCEPTION WHEN invalid_parameter_value THEN NULL; END;
    IF (SELECT active_snapshot FROM publication_channel WHERE channel='fixture') IS NOT NULL
      THEN RAISE EXCEPTION 'failed publish changed pointer'; END IF;
    PERFORM publish_snapshot('fixture','first',NULL,'{"snapshotId":"first"}');
    BEGIN
      DELETE FROM snapshot_scope WHERE snapshot_id='first';
      RAISE EXCEPTION 'published scope editable';
    EXCEPTION WHEN object_not_in_prerequisite_state THEN NULL; END;
    BEGIN
      INSERT INTO raw_document(checkpoint_id,locator,media_type,payload)
       VALUES(cp,'new','application/json',convert_to('{}','UTF8'));
      RAISE EXCEPTION 'sealed checkpoint editable';
    EXCEPTION WHEN object_not_in_prerequisite_state THEN NULL; END;
    INSERT INTO snapshot(id,parent_id,created_at) VALUES('second','first',now());
    INSERT INTO snapshot_scope VALUES('second',reg,'scope',cp2);
    INSERT INTO change_event VALUES('second',reg,'scope','fixture:p:1','withdraw',
      'complete-comparable-scope',cp2,'current','missing');
    UPDATE snapshot SET state='ready' WHERE id='second';
    BEGIN
      PERFORM publish_snapshot('fixture','second','first','{"snapshotId":"second"}');
      RAISE EXCEPTION 'partial withdrawal accepted';
    EXCEPTION WHEN invalid_parameter_value THEN NULL; END;
    IF (SELECT active_snapshot FROM publication_channel WHERE channel='fixture') <> 'first'
       OR (SELECT sealed FROM source_checkpoint WHERE id=cp2)
       OR EXISTS(SELECT FROM publication WHERE snapshot_id='second')
      THEN RAISE EXCEPTION 'failed publication leaked state'; END IF;
    BEGIN
      PERFORM publish_snapshot('fixture','second',NULL,'{"snapshotId":"second"}');
      RAISE EXCEPTION 'stale publication predecessor accepted';
    EXCEPTION WHEN serialization_failure THEN NULL; END;
    RAISE NOTICE 'cx-index publication constraints: pass';
END;
$$;
ROLLBACK;
