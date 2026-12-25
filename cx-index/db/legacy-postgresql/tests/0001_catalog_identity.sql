-- SPDX-License-Identifier: Apache-2.0
-- Run on a fresh dedicated test DB after 0001_catalog_identity.sql.
-- No production schema mutation: all fixture data rolls back.
BEGIN;
SET LOCAL search_path = cx_index, pg_catalog;
DO $$
DECLARE
    va bigint; vb bigint; pa bigint; pb bigint; sem bigint; str bigint;
    rev bigint; rev2 bigint; x64 bigint; arm64 bigint; art bigint;
    cp bigint; cp2 bigint; doc bigint; ob bigint; n bigint;
    known_empty jsonb := '{"state":"known","value":""}';
    unknown_part jsonb := '{"state":"unknown"}';
    none_part jsonb := '{"state":"not-applicable"}';
BEGIN
    INSERT INTO provider VALUES ('vcpkg','port','1'),('conan','recipe','1');
    INSERT INTO registry(provider_id,registry_key,origin) VALUES ('vcpkg','official','fixture') RETURNING id INTO va;
    INSERT INTO registry(provider_id,registry_key,origin) VALUES ('conan','center','fixture') RETURNING id INTO vb;
    INSERT INTO package(registry_id,external_id,namespace,canonical_name,kind)
        VALUES(va,'fixture:vcpkg:fmt',unknown_part,'fmt','port') RETURNING id INTO pa;
    INSERT INTO package(registry_id,external_id,namespace,canonical_name,kind)
        VALUES(vb,'fixture:conan:fmt',known_empty,'fmt','recipe') RETURNING id INTO pb;
    SELECT count(*) INTO n FROM package WHERE canonical_name='fmt';
    IF n<>2 THEN RAISE EXCEPTION 'cross-provider package identity collapsed'; END IF;

    INSERT INTO version(package_id,scheme,raw_version,comparison_family)
        VALUES(pa,'version-semver','1.2.3','vcpkg-semver') RETURNING id INTO sem;
    INSERT INTO version(package_id,scheme,raw_version,comparison_family)
        VALUES(pa,'version-string','1.2.3','vcpkg-string') RETURNING id INTO str;
    IF sem=str THEN RAISE EXCEPTION 'version scheme identity collapsed'; END IF;
    INSERT INTO revision(version_id,revision_kind,raw_revision,provider_order)
        VALUES(sem,'port-version','{"state":"known","value":"0"}',0) RETURNING id INTO rev;
    INSERT INTO revision(version_id,revision_kind,raw_revision,provider_order)
        VALUES(sem,'port-version','{"state":"known","value":"1"}',1) RETURNING id INTO rev2;
    INSERT INTO variant(revision_id,variant_kind,exact_variant_key,os,arch,abi)
        VALUES(rev,'triplet','{"state":"known","value":"x64-linux"}',
               '{"state":"known","value":"linux"}','{"state":"known","value":"x86_64"}',unknown_part)
        RETURNING id INTO x64;
    INSERT INTO variant(revision_id,variant_kind,exact_variant_key,os,arch,abi)
        VALUES(rev,'triplet','{"state":"known","value":"arm64-linux"}',
               '{"state":"known","value":"linux"}','{"state":"known","value":"arm64"}',none_part)
        RETURNING id INTO arm64;
    INSERT INTO artifact(variant_id,artifact_kind,artifact_key,package_revision)
        VALUES(x64,'source',known_empty,none_part) RETURNING id INTO art;
    INSERT INTO record_identity VALUES ('fixture:record:x64',va,rev,x64,art);
    INSERT INTO record_identity VALUES ('fixture:record:arm64',va,rev,arm64,NULL);
    BEGIN
        INSERT INTO record_identity VALUES ('fixture:wrong',vb,rev,x64,art);
        RAISE EXCEPTION 'wrong registry accepted';
    EXCEPTION WHEN foreign_key_violation THEN NULL; END;
    BEGIN
        INSERT INTO record_identity VALUES ('fixture:wrong-variant',va,rev2,x64,art);
        RAISE EXCEPTION 'wrong revision accepted';
    EXCEPTION WHEN foreign_key_violation THEN NULL; END;
    BEGIN
        INSERT INTO variant(revision_id,variant_kind,exact_variant_key,os,arch,abi)
            VALUES(rev,'triplet','{"state":"known","value":"x64-linux"}',unknown_part,unknown_part,unknown_part);
        RAISE EXCEPTION 'duplicate exact variant accepted';
    EXCEPTION WHEN unique_violation THEN NULL; END;
    BEGIN
        INSERT INTO package(registry_id,external_id,namespace,canonical_name,kind)
            VALUES(va,'fixture:malformed','{"state":"known"}','new','port');
        RAISE EXCEPTION 'malformed coordinate accepted';
    EXCEPTION WHEN check_violation THEN NULL; END;

    INSERT INTO source_checkpoint(registry_id,scope_key,upstream_token,collector_version,source_schema,observed_at)
        VALUES(va,'linux','commit-a','1','fixture',now()) RETURNING id INTO cp;
    INSERT INTO source_checkpoint(registry_id,scope_key,upstream_token,collector_version,source_schema,observed_at)
        VALUES(va,'linux','commit-b','1','fixture',now()) RETURNING id INTO cp2;
    INSERT INTO raw_document(checkpoint_id,locator,media_type,payload)
        VALUES(cp,'ports/fmt/manifest','application/json',convert_to('{}','UTF8')) RETURNING id INTO doc;
    INSERT INTO observation(checkpoint_id,registry_id,scope_key,stable_id,document_id,ordinal,normalized,observed_at)
        VALUES(cp,va,'linux','fixture:record:x64',doc,0,'{}',now()) RETURNING id INTO ob;
    INSERT INTO coverage VALUES(cp,'current','complete','{}',1,NULL);
    INSERT INTO coverage VALUES(cp2,'current','partial','{}',0,'fixture missing page');

    INSERT INTO snapshot(id,created_at) VALUES ('first',now());
    INSERT INTO snapshot(id,parent_id,created_at) VALUES ('second','first',now());
    INSERT INTO snapshot_scope VALUES ('first',va,'linux',cp),('second',va,'linux',cp2);
    INSERT INTO snapshot_record(snapshot_id,registry_id,scope_key,stable_id,observation_id,availability)
        VALUES('first',va,'linux','fixture:record:x64',ob,'observed'),
              ('second',va,'linux','fixture:record:x64',ob,'not-observed');
    -- An owning snapshot can reference an older observation in the same
    -- scope (partial input does not erase facts); wrong identity/scope fails.
    BEGIN
        INSERT INTO snapshot_record(snapshot_id,registry_id,scope_key,stable_id,observation_id,availability)
            VALUES('second',va,'linux','fixture:record:arm64',ob,'observed');
        RAISE EXCEPTION 'cross-identity observation accepted';
    EXCEPTION WHEN foreign_key_violation THEN NULL; END;
    BEGIN
        INSERT INTO observation(checkpoint_id,registry_id,scope_key,stable_id,document_id,ordinal,normalized,observed_at)
            VALUES(cp2,va,'linux','fixture:record:x64',doc,1,'{}',now());
        RAISE EXCEPTION 'wrong document checkpoint accepted';
    EXCEPTION WHEN foreign_key_violation THEN NULL; END;
    IF (SELECT count(*) FROM snapshot_record WHERE capability='metadata-only')<>2
        THEN RAISE EXCEPTION 'metadata-only default incorrect'; END IF;
    RAISE NOTICE 'cx-index identity and constraints: pass';
END;
$$;
ROLLBACK;
