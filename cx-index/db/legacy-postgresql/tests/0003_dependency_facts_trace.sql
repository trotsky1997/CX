-- SPDX-License-Identifier: Apache-2.0
BEGIN;
SET LOCAL search_path = cx_index, pg_catalog;
DO $$
DECLARE reg bigint; other_reg bigint; p bigint; target bigint; wrong_target bigint;
    v bigint; r bigint; cp bigint; doc bigint; ob bigint;
BEGIN
    INSERT INTO provider VALUES ('fixture','coordinate','1'),('other','coordinate','1');
    INSERT INTO registry(provider_id,registry_key,origin) VALUES ('fixture','local','fixture') RETURNING id INTO reg;
    INSERT INTO registry(provider_id,registry_key,origin) VALUES ('other','local','fixture') RETURNING id INTO other_reg;
    INSERT INTO package(registry_id,external_id,namespace,canonical_name,kind)
      VALUES(reg,'fixture:owner','{"state":"unknown"}','owner','library') RETURNING id INTO p;
    INSERT INTO package(registry_id,external_id,namespace,canonical_name,kind)
      VALUES(reg,'fixture:fmt','{"state":"unknown"}','fmt','library') RETURNING id INTO target;
    INSERT INTO package(registry_id,external_id,namespace,canonical_name,kind)
      VALUES(other_reg,'other:fmt','{"state":"unknown"}','fmt','library') RETURNING id INTO wrong_target;
    INSERT INTO version(package_id,scheme,raw_version,comparison_family)
      VALUES(p,'fixture','1','fixture') RETURNING id INTO v;
    INSERT INTO revision(version_id,revision_kind,raw_revision)
      VALUES(v,'fixture','{"state":"unknown"}') RETURNING id INTO r;
    INSERT INTO record_identity VALUES ('fixture:owner:1',reg,r,NULL,NULL);
    INSERT INTO source_checkpoint(registry_id,scope_key,upstream_token,collector_version,source_schema,observed_at)
      VALUES(reg,'scope','first','1','fixture',now()) RETURNING id INTO cp;
    INSERT INTO raw_document(checkpoint_id,locator,media_type,payload)
      VALUES(cp,'manifest','application/json',convert_to('{}','UTF8')) RETURNING id INTO doc;
    INSERT INTO observation(checkpoint_id,registry_id,scope_key,stable_id,document_id,ordinal,normalized,observed_at)
      VALUES(cp,reg,'scope','fixture:owner:1',doc,0,'{}',now()) RETURNING id INTO ob;
    INSERT INTO coverage VALUES(cp,'current','complete','{}',1,NULL),(cp,'history','unknown','{}',0,NULL),
      (cp,'target','unknown','{}',0,NULL);
    INSERT INTO feature VALUES(ob,'ssl','enabled','{"default":true}');
    INSERT INTO component VALUES(ob,'core','{"state":"known","value":"library"}','{}');
    INSERT INTO dependency_clause VALUES(ob,0,'ssl','core','any','host',
      '{"state":"known","value":"host"}','{"state":"known","value":"linux & ssl"}',
      '{"and":["linux","ssl"]}','represented');
    INSERT INTO dependency_member VALUES
      (ob,0,0,'{"name":"fmt","provider":"fixture"}','{"state":"known","value":">=1"}',
       '{"state":"known","value":"fixture-semver"}','disabled','["headers"]',reg,target,'explicit-coordinate'),
      (ob,0,1,'{"name":"fmt"}','{"state":"unknown"}','{"state":"unknown"}','unknown','[]',NULL,NULL,'ambiguous');
    INSERT INTO publication_channel(channel) VALUES('fixture');
    INSERT INTO snapshot(id,created_at) VALUES('first',now());
    INSERT INTO snapshot_scope VALUES('first',reg,'scope',cp);
    INSERT INTO snapshot_record(snapshot_id,registry_id,scope_key,stable_id,observation_id,availability)
      VALUES('first',reg,'scope','fixture:owner:1',ob,'observed');
    UPDATE snapshot SET state='ready' WHERE id='first';
    PERFORM publish_snapshot('fixture','first',NULL,'{"snapshotId":"first"}');
    IF (SELECT count(*) FROM published_dependency_facts WHERE snapshot_id='first')<>2
       OR NOT EXISTS(SELECT FROM published_dependency_facts WHERE snapshot_id='first' AND
          member_ordinal=0 AND owner_feature='ssl' AND owner_component='core' AND group_kind='any'
          AND role='host' AND condition_state='represented' AND feature_intent='["headers"]'::jsonb
          AND default_feature_state='disabled' AND source_target_package_id=target
          AND capability='metadata-only')
       OR NOT EXISTS(SELECT FROM published_dependency_facts WHERE snapshot_id='first'
          AND member_ordinal=1 AND source_target_state='ambiguous' AND source_target_package_id IS NULL)
      THEN RAISE EXCEPTION 'published dependency observation projection mismatch'; END IF;
    BEGIN
      UPDATE dependency_member SET source_target_state='unknown' WHERE observation_id=ob AND ordinal=1;
      RAISE EXCEPTION 'published dependency evidence editable';
    EXCEPTION WHEN object_not_in_prerequisite_state THEN NULL; END;
    BEGIN
      INSERT INTO feature VALUES(ob,'late','unknown','{}');
      RAISE EXCEPTION 'new feature admitted after evidence seal';
    EXCEPTION WHEN object_not_in_prerequisite_state THEN NULL; END;
    RAISE NOTICE 'actual publication-bound dependency projection and sealed source evidence: pass';
END;
$$;
ROLLBACK;
