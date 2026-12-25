-- SPDX-License-Identifier: Apache-2.0
-- Independent production DB instrumentation: two actual publications,
-- represented partial scope carrying the prior observation unchanged.
BEGIN;
SET LOCAL search_path = cx_index, pg_catalog;
DO $$
DECLARE reg bigint; p bigint; v bigint; r bigint; cp bigint; cp2 bigint;
    doc bigint; ob bigint; first_time timestamptz;
BEGIN
    INSERT INTO provider VALUES ('trace','fixture','1');
    INSERT INTO registry(provider_id,registry_key,origin) VALUES ('trace','local','fixture') RETURNING id INTO reg;
    INSERT INTO package(registry_id,external_id,namespace,canonical_name,kind)
      VALUES(reg,'trace:p','{"state":"not-applicable"}','p','library') RETURNING id INTO p;
    INSERT INTO version(package_id,scheme,raw_version,comparison_family)
      VALUES(p,'fixture','1','fixture') RETURNING id INTO v;
    INSERT INTO revision(version_id,revision_kind,raw_revision) VALUES(v,'fixture','{"state":"unknown"}') RETURNING id INTO r;
    INSERT INTO record_identity VALUES ('trace:p:1',reg,r,NULL,NULL);
    INSERT INTO source_checkpoint(registry_id,scope_key,upstream_token,collector_version,source_schema,observed_at)
      VALUES(reg,'scope','first','1','fixture',now()) RETURNING id INTO cp;
    INSERT INTO source_checkpoint(registry_id,scope_key,upstream_token,collector_version,source_schema,observed_at)
      VALUES(reg,'scope','second','1','fixture',now()) RETURNING id INTO cp2;
    INSERT INTO raw_document(checkpoint_id,locator,media_type,payload)
      VALUES(cp,'manifest','application/json',convert_to('{}','UTF8')) RETURNING id INTO doc;
    INSERT INTO observation(checkpoint_id,registry_id,scope_key,stable_id,document_id,ordinal,normalized,observed_at)
      VALUES(cp,reg,'scope','trace:p:1',doc,0,'{"name":"p"}',now()) RETURNING id INTO ob;
    INSERT INTO coverage VALUES(cp,'current','complete','{}',1,NULL),(cp,'history','unknown','{}',0,NULL),(cp,'target','unknown','{}',0,NULL),
      (cp2,'current','partial','{}',0,'page unavailable'),(cp2,'history','unknown','{}',0,NULL),(cp2,'target','unknown','{}',0,NULL);
    INSERT INTO publication_channel(channel) VALUES('trace');
    INSERT INTO snapshot(id,created_at) VALUES('trace-first',now());
    INSERT INTO snapshot_scope VALUES('trace-first',reg,'scope',cp);
    INSERT INTO snapshot_record(snapshot_id,registry_id,scope_key,stable_id,observation_id,availability)
      VALUES('trace-first',reg,'scope','trace:p:1',ob,'observed');
    UPDATE snapshot SET state='ready' WHERE id='trace-first';
    PERFORM publish_snapshot('trace','trace-first',NULL,'{"snapshotId":"trace-first"}');
    SELECT published_at INTO STRICT first_time FROM publication WHERE snapshot_id='trace-first';

    INSERT INTO snapshot(id,parent_id,created_at) VALUES('trace-second','trace-first',now());
    INSERT INTO snapshot_scope VALUES('trace-second',reg,'scope',cp2);
    INSERT INTO snapshot_record(snapshot_id,registry_id,scope_key,stable_id,observation_id,availability)
      VALUES('trace-second',reg,'scope','trace:p:1',ob,'not-observed');
    UPDATE snapshot SET state='ready' WHERE id='trace-second';
    PERFORM publish_snapshot('trace','trace-second','trace-first','{"snapshotId":"trace-second"}');
    IF (SELECT active_snapshot FROM publication_channel WHERE channel='trace') <> 'trace-second'
       OR (SELECT count(*) FROM publication WHERE snapshot_id IN ('trace-first','trace-second'))<>2
       OR (SELECT published_at FROM publication WHERE snapshot_id='trace-first') IS DISTINCT FROM first_time
       OR (SELECT count(*) FROM snapshot_record WHERE observation_id=ob AND capability='metadata-only')<>2
       OR (SELECT count(*) FROM source_checkpoint WHERE id IN (cp,cp2) AND sealed)<>2
       OR EXISTS(SELECT FROM change_event WHERE snapshot_id IN ('trace-first','trace-second'))
      THEN RAISE EXCEPTION 'publication state instrumentation mismatch'; END IF;
    RAISE NOTICE 'actual publication pointer, historical snapshot, partial scope and sealed evidence: pass';
END;
$$;
ROLLBACK;
