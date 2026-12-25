#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual local publication, explicit pinned page and independent SQLite parity."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", required=True, type=Path)
    parser.add_argument("--fixture", required=True, type=Path)
    args = parser.parse_args()
    cx = args.cx.resolve()
    fixture = json.loads(args.fixture.read_text(encoding="utf-8"))
    with tempfile.TemporaryDirectory(prefix="cx-index-snapshot-cursor-") as directory:
        root = Path(directory)
        publication = root / "publication"
        request = root / "request.json"

        def call(*argv, status=0):
            command = [str(cx), "registry", "catalog", *map(str, argv), "--json"]
            result = subprocess.run(command, cwd=root, capture_output=True, text=True, timeout=30)
            assert result.returncode == status, (command, result.returncode, result.stdout, result.stderr)
            return json.loads(result.stdout)

        def publish(snapshot):
            source = root / f"{snapshot}.json"
            source.write_text(json.dumps(fixture["snapshots"][snapshot]), encoding="utf-8")
            report = call("publish-local", "--catalog", source, "--snapshot", snapshot, "--out", publication)
            assert report["written"] and not report["consumptionAllowed"], report
            info = call("publication-info", "--catalog", publication, "--snapshot", snapshot)
            assert info["selected"]["snapshotId"] == snapshot, info
            return publication / info["selected"]["path"]

        def page(path, cursor=None, status=0):
            query = dict(fixture["query"])
            if cursor is not None:
                query["cursor"] = cursor
            request.write_text(json.dumps(query), encoding="utf-8")
            return call("page", "--catalog", path, "--request", request, status=status)

        def ids(result):
            return [row["id"] for row in result["records"]]

        def assert_detail(report, snapshot):
            assert report["sources"][0]["snapshotId"] == snapshot, report
            assert not report["consumptionAllowed"], report
            assert len(report["records"]) == 1, report
            row = report["records"][0]
            expected = fixture["expected"][snapshot]["C"]
            assert row["id"] == expected["id"], row
            assert row["identity"]["revision"] == expected["revision"], row
            assert row["identity"]["variant"]["abi"] == expected["abi"], row
            assert row["package"]["source"]["revision"] == expected["revision"], row
            assert row["sourceIds"] == ["fixture-c-" + expected["revision"]], row
            assert row["capability"] == "metadata-only", row
            return row

        p1 = publish("S1")
        first = page(p1)
        assert first["sources"][0]["snapshotId"] == "S1", first
        assert ids(first) == fixture["expected"]["S1"]["first"] and first["total"] == 3, first
        cursor = first["nextCursor"]
        assert cursor is not None and cursor["nativeId"] == "B-r1", first

        # A real publisher moves active from S1 to S2; the old page remains
        # tied to S1's exact manifest/path, not to the mutable publication root.
        p2 = publish("S2")
        second = page(p1, cursor)
        assert second["sources"][0]["snapshotId"] == "S1", second
        assert ids(second) == fixture["expected"]["S1"]["remaining"], second
        assert second["nextCursor"] is None and second["total"] == 3, second
        current = page(publication)
        assert current["sources"][0]["snapshotId"] == "S2", current
        assert ids(current) == fixture["expected"]["S2"]["first"] and current["total"] == 4, current
        rest = page(p2, current["nextCursor"])
        assert ids(rest) == fixture["expected"]["S2"]["remaining"], rest
        assert rest["nextCursor"] is None, rest
        wrong = page(p2, cursor, status=1)
        assert "snapshot_mismatch" in json.dumps(wrong), wrong

        for snapshot, path in (("S1", p1), ("S2", p2)):
            direct = call("show", "fmt", "--provider", "fixture-c", "--catalog", publication,
                          "--snapshot", snapshot, "--include-package")
            chosen = assert_detail(direct, snapshot)
            db = root / f"{snapshot}.sqlite"
            call("index", "--catalog", path, "--database", db)
            sqlite_query = call("query-index", "--database", db, "--provider", "fixture-c",
                                "--name", "fmt", "--include-package")
            row = assert_detail(sqlite_query, snapshot)
            assert row["identity"] == chosen["identity"] and row["package"] == chosen["package"], row
            all_rows = call("query-index", "--database", db, "--name", "fmt", "--include-package")
            assert ids(all_rows) == fixture["expected"][snapshot]["first"] + fixture["expected"][snapshot]["remaining"], all_rows

        print("actual local S1 cursor after S2 publish: old C; latest A/AA; pinned C revision/ABI/source; SQLite parity", flush=True)


if __name__ == "__main__":
    main()
