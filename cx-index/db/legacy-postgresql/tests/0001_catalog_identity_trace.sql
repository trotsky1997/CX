-- SPDX-License-Identifier: Apache-2.0
-- Separate PostgreSQL production-state probe: inspect actual relational
-- constraints and rollback state from the preceding fixture transaction.
-- Run with psql -v ON_ERROR_STOP=1 after the unit script.
BEGIN READ ONLY;
SET LOCAL search_path = cx_index, pg_catalog;
DO $$
DECLARE n bigint;
BEGIN
    IF (SELECT format FROM schema_version) <> 'cx-index-db/1'
        THEN RAISE EXCEPTION 'schema version mismatch'; END IF;
    SELECT count(*) INTO n FROM pg_constraint
      WHERE connamespace='cx_index'::regnamespace AND contype='f';
    IF n < 18 THEN RAISE EXCEPTION 'missing installed foreign keys: %', n; END IF;
    IF EXISTS (SELECT FROM package) OR EXISTS (SELECT FROM observation)
       OR EXISTS (SELECT FROM snapshot_record)
        THEN RAISE EXCEPTION 'fixture transaction did not roll back'; END IF;
    RAISE NOTICE 'cx-index actual schema foreign keys and rolled-back fixture state: %', n;
END;
$$;
ROLLBACK;
