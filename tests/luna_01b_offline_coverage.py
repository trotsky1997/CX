"""Offline, source-scoped interpretation of the snapshot cursor fixture.

This is intentionally stdlib-only and does not invoke a native CX binary.
"""

import copy
import json
import pathlib
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[1]
FIXTURE = ROOT / "cx-index" / "fixtures" / "snapshot-cursor-contract.json"


def interpret(view):
    coverage = view["coverage"]
    if coverage.get("status") != "partial" or coverage.get("complete") is not False:
        raise ValueError("coverage is not explicitly partial")
    for source in view["manifest"]["sources"]:
        if source["coverage"] != coverage:
            raise ValueError("source coverage disagrees with view coverage")
    if any(record.get("capability") != "metadata-only" for record in view["records"]):
        raise ValueError("non-metadata observation in offline view")
    return [record["id"] for record in view["records"]]


class OfflineCoverageContract(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.document = json.loads(FIXTURE.read_text(encoding="utf-8"))

    def test_partial_metadata_pages_have_observable_membership(self):
        expected = self.document["expected"]
        for snapshot_id in ("S1", "S2"):
            view = self.document["snapshots"][snapshot_id]
            observed = interpret(view)
            # Raw fixture order is not native pager-order evidence.
            self.assertCountEqual(observed, expected[snapshot_id]["first"] + expected[snapshot_id]["remaining"])
            self.assertEqual(
                set(expected[snapshot_id]["first"]).intersection(expected[snapshot_id]["remaining"]),
                set(),
            )
            self.assertEqual(
                set(observed).intersection(expected[snapshot_id]["first"]),
                set(expected[snapshot_id]["first"]),
            )
            self.assertEqual(
                set(observed).intersection(expected[snapshot_id]["remaining"]),
                set(expected[snapshot_id]["remaining"]),
            )
            selected = next(record for record in view["records"] if record["id"] == expected[snapshot_id]["C"]["id"])
            self.assertEqual(selected["identity"]["revision"], expected[snapshot_id]["C"]["revision"])
            self.assertEqual(selected["identity"]["variant"]["abi"], expected[snapshot_id]["C"]["abi"])

    def test_contradictory_complete_claim_is_negative_control(self):
        invalid = copy.deepcopy(self.document["snapshots"]["S1"])
        invalid["coverage"]["complete"] = True
        with self.assertRaisesRegex(ValueError, "not explicitly partial"):
            interpret(invalid)


if __name__ == "__main__":
    unittest.main()
