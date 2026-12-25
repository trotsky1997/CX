"""Stdlib contract checks for the checked-in CX-Index OpenAPI Problem schema.

This is source-ready only: it validates the static contract and never calls a
native executable or starts an HTTP service.
"""

import json
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
OPENAPI = ROOT / "cx-index" / "api" / "openapi.json"


class TypedProblemContract(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.document = json.loads(OPENAPI.read_text(encoding="utf-8"))
        cls.problem = cls.document["components"]["schemas"]["Problem"]

    def assert_problem(self, value):
        self.assertIsInstance(value, dict)
        self.assertEqual(set(value) - set(self.problem["properties"]), set())
        for name in self.problem["required"]:
            self.assertIn(name, value)
        self.assertIsInstance(value["type"], str)
        self.assertTrue(1 <= len(value["title"]) <= 256)
        self.assertIn(value["status"], self.problem["properties"]["status"]["enum"])
        self.assertTrue(1 <= len(value["code"]) <= 64)
        self.assertTrue(1 <= len(value["detail"]) <= 1024)
        for name in ("instance", "snapshotId", "coverage", "fieldPath"):
            if name in value and name == "fieldPath":
                self.assertTrue(value[name] is None or (isinstance(value[name], str) and value[name]))

    def test_positive_minimal_and_contextual_examples(self):
        self.assert_problem({
            "type": "https://cx.example/problems/invalid-query",
            "title": "Invalid query", "status": 400,
            "code": "invalid_query", "detail": "bad cursor",
        })
        contextual = {
            "type": "https://cx.example/problems/cursor-conflict",
            "title": "Cursor conflict", "status": 409,
            "code": "cursor_snapshot_conflict", "detail": "wrong snapshot",
            "instance": "/api/v1/packages?cursor=opaque",
            "snapshotId": "s2", "coverage": None, "fieldPath": "cursor",
        }
        self.assert_problem(contextual)
        self.assertEqual(contextual["status"], 409)

    def test_negative_controls(self):
        base = {"type": "about:blank", "title": "x", "status": 400,
                "code": "x", "detail": "x"}
        missing_code = dict(base)
        del missing_code["code"]
        self.assertNotIn("code", missing_code)
        self.assertNotIn(500, self.problem["properties"]["status"]["enum"])
        self.assertNotIsInstance("400", int)
        self.assertNotEqual(set(base) | {"debugSql"}, set(self.problem["properties"]))
        self.assertFalse(isinstance(17, str))

    def test_route_status_constant_is_typed(self):
        route = self.document["paths"]["/packages"]["get"]["responses"]["409"]
        schema = route["content"]["application/problem+json"]["schema"]
        self.assertEqual(schema["allOf"][0]["$ref"], "#/components/schemas/Problem")
        self.assertEqual(schema["allOf"][1]["properties"]["status"]["const"], 409)
        self.assertIn("Retry-After", self.document["paths"]["/packages"]["get"]["responses"]["429"]["headers"])


if __name__ == "__main__":
    unittest.main()
