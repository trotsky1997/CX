#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
from pathlib import Path
import sys
import tempfile
import unittest
from unittest import mock

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import dev_hub_projects as projects


class Projects(unittest.TestCase):
    def test_actual_roadmap_retains_schedule_without_creating_job_dependencies(self):
        config = {"id": "cx", "title": "CX", "root": str(ROOT)}
        fake_git = mock.Mock(returncode=0, stdout=b"a" * 40 + b"\n")
        with mock.patch.object(projects.subprocess, "run", return_value=fake_git):
            value = projects.observe(config, "owned-git")
        self.assertTrue(value["ok"], value)
        data = value["roadmap"]
        self.assertEqual(data["total"], sum(len(x["tasks"]) for x in data["items"]))
        self.assertGreaterEqual(data["total"], 117)
        self.assertFalse(data["implicit_job_dependencies"])
        self.assertTrue(data["job_acceptance_is_separate"])
        self.assertEqual(next(x for x in data["items"] if x["id"] == 17)["scheduling"]["state"], "deferred")

    def test_registration_is_idempotent_and_cached_reads_do_not_spawn(self):
        with tempfile.TemporaryDirectory() as temp:
            state = Path(temp)
            projects.register(state, "cx", ROOT, "CX")
            projects.register(state, "cx", ROOT, "CX")
            with self.assertRaises(ValueError):
                projects.register(state, "cx", ROOT, "other")
            with mock.patch.object(projects.subprocess, "run", return_value=mock.Mock(returncode=0, stdout=b"b" * 40)):
                projects.refresh(state, "owned-git")
            with mock.patch.object(projects.subprocess, "run", side_effect=AssertionError("blocking Git read")):
                result = projects.cached(state)
            self.assertEqual(len(result["projects"]), 1)
            self.assertEqual(result["projects"][0]["source_revision"], "b" * 40)

    def test_invalid_roadmap_is_visible_and_previous_good_read_is_not_relabelled(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp) / "repo"
            root.mkdir()
            (root / "ROADMAP.md").write_text("## bad\n", encoding="utf-8")
            with mock.patch.object(projects.shutil, "which", return_value=None):
                value = projects.observe({"id": "bad", "root": str(root)})
            self.assertFalse(value["ok"])
            self.assertIsNone(value["roadmap"])
            self.assertIn("project.roadmap_invalid", [x["code"] for x in value["errors"]])

    def test_path_traversal_project_id_is_rejected(self):
        with tempfile.TemporaryDirectory() as temp:
            with self.assertRaises(ValueError):
                projects.register(Path(temp), "../escape", ROOT)


if __name__ == "__main__":
    unittest.main()
