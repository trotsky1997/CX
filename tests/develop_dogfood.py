#!/usr/bin/env python3
import importlib.util
import sys
import tomllib
import unittest
from pathlib import Path
from unittest.mock import patch
import subprocess
import tempfile
import shutil
import json

REPO = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("develop", REPO / "tools/develop.py")
develop = importlib.util.module_from_spec(spec)
spec.loader.exec_module(develop)


class NativeDogfood(unittest.TestCase):
    def test_cpu_tensor_graph_native_source_closure(self):
        # Graph construction, CPU execution and autograd are compiled into both
        # native front ends. Their directly referenced CPU operators must also
        # be linked, not just present in the separate cx-tensor package.
        operators = {
            "pool", "convolution", "convolution_transpose", "resize2d",
            "group_norm", "batch_norm", "dropout", "log_softmax", "tensordot",
            "activation_backward", "pool_backward", "convolution_backward",
            "convolution_transpose_backward", "group_norm_backward",
            "batch_norm_backward", "resize2d_backward", "log_softmax_backward",
            "tensordot_backward", "repeat", "index_ops", "where", "compare", "l2_norm_backward", "distance", "cosine_similarity_backward", "sort", "loss_more", "masked_mse_loss", "masked_huber_loss", "pixel_shuffle", "scatter_reduce", "scatter_reduce_backward", "label_smoothed_cross_entropy", "adaptive_pool", "embedding_backward", "recurrent", "gru_cell_backward",
        }
        required = {
            f"support/cx/tensor/{name}.cpp"
            for name in operators | {"graph_build", "graph_execute", "autograd"}
        }
        for member in ("cx-tensor", "cx", "cx-editor-runtime"):
            with self.subTest(member=member):
                native = tomllib.loads(
                    (REPO / "packages" / member / "cx.toml").read_text()
                )["native"]
                for source in required:
                    self.assertEqual(native["sources"].count(source), 1, source)

    def test_real_members(self):
        commands = develop.commands_for("cx", "dogfood", None)
        self.assertEqual([c[1] for c in commands], ["build"] * 2 + ["test"] * 63)
        self.assertIn("cx-native-cxlint-fact-import-test", [c[-1] for c in commands])
        self.assertIn("cx-native-ipc-frame-limits-test", [c[-1] for c in commands])
        for c in commands:
            self.assertEqual(c[2:-2], ["--cpp", "29"])
            self.assertTrue((REPO / "packages" / c[-1] / "cx.toml").is_file())

    def test_native_test_dev_link_scope_member(self):
        name = "cx-native-test-dev-link-scope-test"
        members = tomllib.loads((REPO / "cx.toml").read_text())["workspace"]["members"]
        commands = develop.commands_for("cx", "dogfood", None, offline=True)
        self.assertEqual(commands.count(["cx", "test", "--cpp", "29", "-p", name, "--offline"]), 1)
        native = tomllib.loads((REPO / members[name] / "cx.toml").read_text())["native"]
        self.assertEqual(native["kind"], "test")
        self.assertEqual(native["label"], "unit")
        self.assertFalse(native["modules"])
        self.assertEqual(native["sources"], ['tests/native_test_dev_link_scope.cpp'])
        self.assertEqual(native["common"]["includes"], ["src", "support", "third_party/include"])
        for source in native["sources"]:
            self.assertTrue((REPO / source).is_file())
        self.assertEqual(len(commands), 65)
        develop.validate_dogfood_workspace(REPO)

    def test_native_observation_json_member(self):
        name = "cx-native-test-observation-json-test"
        members = tomllib.loads((REPO / "cx.toml").read_text())["workspace"]["members"]
        commands = develop.commands_for("cx", "dogfood", None, offline=True)
        self.assertEqual(commands.count(["cx", "test", "--cpp", "29", "-p", name, "--offline"]), 1)
        native = tomllib.loads((REPO / members[name] / "cx.toml").read_text())["native"]
        self.assertEqual(native["kind"], "test")
        self.assertEqual(native["label"], "unit")
        self.assertFalse(native["modules"])
        self.assertEqual(native["sources"], ['tests/cx_test_observation_json.cpp', 'src/cx_test_runner.cpp'])
        self.assertEqual(native["common"]["includes"], ["src", "support", "third_party/include"])
        for source in native["sources"]:
            self.assertTrue((REPO / source).is_file())
        self.assertEqual(len(commands), 65)
        develop.validate_dogfood_workspace(REPO)

    def test_native_named_case_glob_member(self):
        name = "cx-native-test-named-case-glob-test"
        members = tomllib.loads((REPO / "cx.toml").read_text())["workspace"]["members"]
        commands = develop.commands_for("cx", "dogfood", None, offline=True)
        self.assertEqual(commands.count(["cx", "test", "--cpp", "29", "-p", name, "--offline"]), 1)
        native = tomllib.loads((REPO / members[name] / "cx.toml").read_text())["native"]
        self.assertEqual(native["kind"], "test")
        self.assertEqual(native["label"], "unit")
        self.assertFalse(native["modules"])
        self.assertEqual(native["sources"], ['tests/cx_test_named_case_glob.cpp'])
        for source in native["sources"]:
            self.assertTrue((REPO / source).is_file())
        self.assertEqual(len(commands), 65)
        develop.validate_dogfood_workspace(REPO)

    def test_native_legacy_compat_member(self):
        name = "cx-native-test-legacy-compat-test"
        members = tomllib.loads((REPO / "cx.toml").read_text())["workspace"]["members"]
        commands = develop.commands_for("cx", "dogfood", None, offline=True)
        self.assertEqual(commands.count(["cx", "test", "--cpp", "29", "-p", name, "--offline"]), 1)
        native = tomllib.loads((REPO / members[name] / "cx.toml").read_text())["native"]
        self.assertEqual(native["kind"], "test")
        self.assertEqual(native["label"], "unit")
        self.assertFalse(native["modules"])
        self.assertEqual(native["sources"], ['tests/cx_test_legacy_compat.cpp', 'support/cx/test/unit.cpp', 'support/cx/test/capture_streams.cpp', 'support/cx/test/event_listener.cpp', 'support/cx/test/jsonl_report.cpp'])
        self.assertEqual(native["common"]["includes"], ["support", "third_party/include"])
        for source in native["sources"]:
            self.assertTrue((REPO / source).is_file())
        self.assertEqual(len(commands), 65)
        develop.validate_dogfood_workspace(REPO)

    def test_native_repeated_output_member(self):
        name = "cx-native-test-repeated-output-test"
        members = tomllib.loads((REPO / "cx.toml").read_text())["workspace"]["members"]
        commands = develop.commands_for("cx", "dogfood", None, offline=True)
        self.assertEqual(commands.count(["cx", "test", "--cpp", "29", "-p", name, "--offline"]), 1)
        native = tomllib.loads((REPO / members[name] / "cx.toml").read_text())["native"]
        self.assertEqual(native["kind"], "test")
        self.assertEqual(native["label"], "unit")
        self.assertFalse(native["modules"])
        self.assertEqual(native["sources"], ['tests/cx_test_repeated_output.cpp', 'support/cx/test/unit.cpp', 'support/cx/test/capture_streams.cpp', 'support/cx/test/event_listener.cpp', 'support/cx/test/jsonl_report.cpp'])
        for source in native["sources"]:
            self.assertTrue((REPO / source).is_file())
        self.assertEqual(len(commands), 65)
        develop.validate_dogfood_workspace(REPO)

    def test_native_short_macros_member(self):
        name = "cx-native-test-short-macros-test"
        members = tomllib.loads((REPO / "cx.toml").read_text())["workspace"]["members"]
        commands = develop.commands_for("cx", "dogfood", None, offline=True)
        self.assertEqual(commands.count(["cx", "test", "--cpp", "29", "-p", name, "--offline"]), 1)
        native = tomllib.loads((REPO / members[name] / "cx.toml").read_text())["native"]
        self.assertEqual(native["kind"], "test")
        self.assertEqual(native["label"], "unit")
        self.assertFalse(native["modules"])
        self.assertEqual(native["sources"], ['tests/cx_test_short_macros.cpp', 'support/cx/test/unit.cpp', 'support/cx/test/capture_streams.cpp', 'support/cx/test/event_listener.cpp', 'support/cx/test/jsonl_report.cpp'])
        for source in native["sources"]:
            self.assertTrue((REPO / source).is_file())
        self.assertEqual(len(commands), 65)
        develop.validate_dogfood_workspace(REPO)

    def test_native_parameterized_registration_member(self):
        name = "cx-native-test-parameterized-registration-test"
        members = tomllib.loads((REPO / "cx.toml").read_text())["workspace"]["members"]
        commands = develop.commands_for("cx", "dogfood", None, offline=True)
        self.assertEqual(commands.count(["cx", "test", "--cpp", "29", "-p", name, "--offline"]), 1)
        native = tomllib.loads((REPO / members[name] / "cx.toml").read_text())["native"]
        self.assertEqual(native["kind"], "test")
        self.assertEqual(native["label"], "unit")
        self.assertFalse(native["modules"])
        self.assertEqual(native["sources"], ['tests/cx_test_parameterized.cpp', 'tests/cx_test_parameterized_native_main.cpp', 'support/cx/test/unit.cpp', 'support/cx/test/capture_streams.cpp', 'support/cx/test/event_listener.cpp', 'support/cx/test/jsonl_report.cpp'])
        for source in native["sources"]:
            self.assertTrue((REPO / source).is_file())
        self.assertEqual(len(commands), 65)
        develop.validate_dogfood_workspace(REPO)

    def test_native_scoped_results_member(self):
        name = "cx-native-test-scoped-results-test"
        members = tomllib.loads((REPO / "cx.toml").read_text())["workspace"]["members"]
        commands = develop.commands_for("cx", "dogfood", None, offline=True)
        self.assertEqual(commands.count(["cx", "test", "--cpp", "29", "-p", name, "--offline"]), 1)
        native = tomllib.loads((REPO / members[name] / "cx.toml").read_text())["native"]
        self.assertEqual(native["kind"], "test")
        self.assertEqual(native["label"], "unit")
        self.assertFalse(native["modules"])
        self.assertEqual(native["sources"], ['tests/cx_test_fixture_teardown_failure.cpp', 'support/cx/test/scoped_fixture.cpp', 'support/cx/test/runner_main.cpp', 'support/cx/test/unit.cpp', 'support/cx/test/capture_streams.cpp', 'support/cx/test/event_listener.cpp', 'support/cx/test/report.cpp', 'support/cx/test/merge.cpp', 'support/cx/test/junit_report.cpp', 'support/cx/test/tap_report.cpp', 'support/cx/test/jsonl_report.cpp'])
        for source in native["sources"]:
            self.assertTrue((REPO / source).is_file())
        self.assertEqual(len(commands), 65)
        develop.validate_dogfood_workspace(REPO)

    def test_native_named_case_filter_member(self):
        name = "cx-native-test-named-case-filter-test"
        members = tomllib.loads((REPO / "cx.toml").read_text())["workspace"]["members"]
        commands = develop.commands_for("cx", "dogfood", None, offline=True)
        self.assertEqual(commands.count(["cx", "test", "--cpp", "29", "-p", name, "--offline"]), 1)
        native = tomllib.loads((REPO / members[name] / "cx.toml").read_text())["native"]
        self.assertEqual(native["kind"], "test")
        self.assertEqual(native["label"], "unit")
        self.assertFalse(native["modules"])
        self.assertEqual(native["sources"], ['tests/cx_test_named_case_filter.cpp', 'support/cx/test/named_case_filter.cpp', 'support/cx/test/filter.cpp', 'support/cx/regex/regex_impl.cpp', 'support/cx/test/unit.cpp', 'support/cx/test/capture_streams.cpp', 'support/cx/test/event_listener.cpp', 'support/cx/test/jsonl_report.cpp'])
        for source in native["sources"]:
            self.assertTrue((REPO / source).is_file())
        self.assertEqual(len(commands), 65)
        develop.validate_dogfood_workspace(REPO)

    def test_native_captured_report_member(self):
        name = "cx-native-test-captured-report-test"
        members = tomllib.loads((REPO / "cx.toml").read_text())["workspace"]["members"]
        commands = develop.commands_for("cx", "dogfood", None, offline=True)
        self.assertEqual(commands.count(["cx", "test", "--cpp", "29", "-p", name, "--offline"]), 1)
        native = tomllib.loads((REPO / members[name] / "cx.toml").read_text())["native"]
        self.assertEqual(native["kind"], "test")
        self.assertEqual(native["label"], "unit")
        self.assertFalse(native["modules"])
        self.assertEqual(native["sources"], ['tests/cx_test_captured_report.cpp', 'support/cx/test/parallel.cpp', 'support/cx/test/runner_main.cpp', 'support/cx/test/unit.cpp', 'support/cx/test/capture_streams.cpp', 'support/cx/test/event_listener.cpp', 'support/cx/test/report.cpp', 'support/cx/test/merge.cpp', 'support/cx/test/junit_report.cpp', 'support/cx/test/tap_report.cpp', 'support/cx/test/jsonl_report.cpp'])
        for source in native["sources"]:
            self.assertTrue((REPO / source).is_file())
        self.assertEqual(len(commands), 65)
        develop.validate_dogfood_workspace(REPO)

    def test_native_tap_report_member(self):
        name = "cx-native-test-tap-report-test"
        members = tomllib.loads((REPO / "cx.toml").read_text())["workspace"]["members"]
        commands = develop.commands_for("cx", "dogfood", None, offline=True)
        self.assertEqual(commands.count(["cx", "test", "--cpp", "29", "-p", name, "--offline"]), 1)
        native = tomllib.loads((REPO / members[name] / "cx.toml").read_text())["native"]
        self.assertEqual(native["kind"], "test")
        self.assertEqual(native["label"], "unit")
        self.assertFalse(native["modules"])
        self.assertEqual(native["sources"], ['tests/test_tap_report.cpp', 'tests/cx_test_tap_native_main.cpp', 'support/cx/test/unit.cpp', 'support/cx/test/capture_streams.cpp', 'support/cx/test/event_listener.cpp', 'support/cx/test/jsonl_report.cpp', 'support/cx/test/tap_report.cpp'])
        for source in native["sources"]:
            self.assertTrue((REPO / source).is_file())
        self.assertEqual(len(commands), 65)
        develop.validate_dogfood_workspace(REPO)

    def test_native_junit_report_member(self):
        name = "cx-native-test-junit-report-test"
        members = tomllib.loads((REPO / "cx.toml").read_text())["workspace"]["members"]
        commands = develop.commands_for("cx", "dogfood", None, offline=True)
        self.assertEqual(commands.count(["cx", "test", "--cpp", "29", "-p", name, "--offline"]), 1)
        native = tomllib.loads((REPO / members[name] / "cx.toml").read_text())["native"]
        self.assertEqual(native["kind"], "test")
        self.assertEqual(native["label"], "unit")
        self.assertFalse(native["modules"])
        self.assertEqual(native["sources"], ['tests/cx_test_junit_report.cpp', 'support/cx/test/runner_main.cpp', 'support/cx/test/unit.cpp', 'support/cx/test/capture_streams.cpp', 'support/cx/test/event_listener.cpp', 'support/cx/test/report.cpp', 'support/cx/test/merge.cpp', 'support/cx/test/junit_report.cpp', 'support/cx/test/tap_report.cpp', 'support/cx/test/jsonl_report.cpp'])
        for source in native["sources"]:
            self.assertTrue((REPO / source).is_file())
        self.assertEqual(len(commands), 65)
        develop.validate_dogfood_workspace(REPO)

    def test_native_matchers_member(self):
        name = "cx-native-test-matchers-test"
        members = tomllib.loads((REPO / "cx.toml").read_text())["workspace"]["members"]
        commands = develop.commands_for("cx", "dogfood", None, offline=True)
        self.assertEqual(commands.count(["cx", "test", "--cpp", "29", "-p", name, "--offline"]), 1)
        native = tomllib.loads((REPO / members[name] / "cx.toml").read_text())["native"]
        self.assertEqual(native["kind"], "test")
        self.assertEqual(native["label"], "unit")
        self.assertFalse(native["modules"])
        self.assertEqual(native["sources"], ['tests/test_matchers.cpp', 'tests/cx_test_matchers_native_main.cpp', 'support/cx/test/unit.cpp', 'support/cx/test/capture_streams.cpp', 'support/cx/test/event_listener.cpp', 'support/cx/test/jsonl_report.cpp'])
        for source in native["sources"]:
            self.assertTrue((REPO / source).is_file())
        self.assertEqual(len(commands), 65)
        develop.validate_dogfood_workspace(REPO)

    def test_native_stream_capture_member(self):
        name = "cx-native-test-stream-capture-test"
        members = tomllib.loads((REPO / "cx.toml").read_text())["workspace"]["members"]
        commands = develop.commands_for("cx", "dogfood", None, offline=True)
        self.assertEqual(commands.count(["cx", "test", "--cpp", "29", "-p", name, "--offline"]), 1)
        native = tomllib.loads((REPO / members[name] / "cx.toml").read_text())["native"]
        self.assertEqual(native["kind"], "test")
        self.assertEqual(native["label"], "unit")
        self.assertFalse(native["modules"])
        self.assertEqual(native["sources"], ['tests/cx_test_stream_capture.cpp', 'support/cx/test/capture_streams.cpp'])
        for source in native["sources"]:
            self.assertTrue((REPO / source).is_file())
        self.assertEqual(len(commands), 65)
        develop.validate_dogfood_workspace(REPO)

    def test_native_property_shrink_member(self):
        name = "cx-native-test-property-shrink-test"
        members = tomllib.loads((REPO / "cx.toml").read_text())["workspace"]["members"]
        commands = develop.commands_for("cx", "dogfood", None, offline=True)
        self.assertEqual(commands.count(["cx", "test", "--cpp", "29", "-p", name, "--offline"]), 1)
        native = tomllib.loads((REPO / members[name] / "cx.toml").read_text())["native"]
        self.assertEqual(native["kind"], "test")
        self.assertEqual(native["label"], "unit")
        self.assertFalse(native["modules"])
        self.assertEqual(native["sources"], ['tests/cx_test_property.cpp', 'support/cx/test/unit.cpp', 'support/cx/test/capture_streams.cpp', 'support/cx/test/event_listener.cpp', 'support/cx/test/jsonl_report.cpp'])
        for source in native["sources"]:
            self.assertTrue((REPO / source).is_file())
        self.assertEqual(len(commands), 65)
        develop.validate_dogfood_workspace(REPO)

    def test_native_named_property_seeds_member(self):
        name = "cx-native-test-named-property-seeds-test"
        members = tomllib.loads((REPO / "cx.toml").read_text())["workspace"]["members"]
        commands = develop.commands_for("cx", "dogfood", None, offline=True)
        self.assertEqual(commands.count(["cx", "test", "--cpp", "29", "-p", name, "--offline"]), 1)
        native = tomllib.loads((REPO / members[name] / "cx.toml").read_text())["native"]
        self.assertEqual(native["kind"], "test")
        self.assertEqual(native["label"], "unit")
        self.assertFalse(native["modules"])
        self.assertEqual(native["sources"], [
            "tests/cx_test_parameterized_property_cases.cpp",
            "support/cx/test/unit.cpp", "support/cx/test/capture_streams.cpp",
            "support/cx/test/event_listener.cpp", "support/cx/test/jsonl_report.cpp",
        ])
        for source in native["sources"]:
            self.assertTrue((REPO / source).is_file())
        self.assertEqual(len(commands), 65)
        develop.validate_dogfood_workspace(REPO)

    def test_native_model_table_member(self):
        name = "cx-native-test-model-table-test"
        members = tomllib.loads((REPO / "cx.toml").read_text())["workspace"]["members"]
        commands = develop.commands_for("cx", "dogfood", None, offline=True)
        self.assertEqual(commands.count(["cx", "test", "--cpp", "29", "-p", name, "--offline"]), 1)
        manifest = tomllib.loads((REPO / members[name] / "cx.toml").read_text())
        native = manifest["native"]
        self.assertEqual(manifest["package"]["name"], name)
        self.assertEqual(native["kind"], "test")
        self.assertEqual(native["label"], "unit")
        self.assertFalse(native["modules"])
        self.assertEqual(native["sources"], [
            "tests/cx_test_table.cpp", "tests/cx_test_table_native_main.cpp",
            "support/cx/test/unit.cpp", "support/cx/test/capture_streams.cpp",
            "support/cx/test/event_listener.cpp", "support/cx/test/jsonl_report.cpp",
        ])
        for source in native["sources"]:
            self.assertTrue((REPO / source).is_file())
        self.assertEqual(len(commands), 65)
        develop.validate_dogfood_workspace(REPO)

    def test_native_async_test_adapter_member(self):
        name = "cx-native-test-async-adapter-test"
        members = tomllib.loads((REPO / "cx.toml").read_text())["workspace"]["members"]
        commands = develop.commands_for("cx", "dogfood", None, offline=True)
        self.assertEqual(commands.count(["cx", "test", "--cpp", "29", "-p", name, "--offline"]), 1)
        manifest = tomllib.loads((REPO / members[name] / "cx.toml").read_text())
        native = manifest["native"]
        self.assertEqual(manifest["package"]["name"], name)
        self.assertEqual(native["kind"], "test")
        self.assertEqual(native["label"], "unit")
        self.assertFalse(native["modules"])
        self.assertEqual(native["sources"], [
            "tests/cx_test_async.cpp", "tests/cx_test_async_native_main.cpp",
            "support/cx/test/unit.cpp", "support/cx/test/capture_streams.cpp",
            "support/cx/test/event_listener.cpp", "support/cx/test/jsonl_report.cpp",
        ])
        for source in native["sources"]:
            self.assertTrue((REPO / source).is_file())
        self.assertEqual(len(commands), 65)
        develop.validate_dogfood_workspace(REPO)

    def test_native_fixture_assertions_member(self):
        name = "cx-native-test-fixture-assertions-test"
        members = tomllib.loads((REPO / "cx.toml").read_text())["workspace"]["members"]
        commands = develop.commands_for("cx", "dogfood", None, offline=True)
        self.assertEqual(commands.count(["cx", "test", "--cpp", "29", "-p", name, "--offline"]), 1)
        manifest = tomllib.loads((REPO / members[name] / "cx.toml").read_text())
        native = manifest["native"]
        self.assertEqual(manifest["package"]["name"], name)
        self.assertEqual(native["kind"], "test")
        self.assertEqual(native["label"], "unit")
        self.assertFalse(native["modules"])
        self.assertEqual(native["sources"], [
            "tests/test_fixture_hooks.cpp", "tests/test_error_assertions.cpp",
            "tests/scoped_fixture.cpp", "tests/cx_test_fixture_assertions_native_main.cpp",
            "support/cx/test/scoped_fixture.cpp", "support/cx/test/unit.cpp",
            "support/cx/test/capture_streams.cpp", "support/cx/test/event_listener.cpp",
            "support/cx/test/jsonl_report.cpp",
        ])
        for source in native["sources"]:
            self.assertTrue((REPO / source).is_file())
        self.assertEqual(len(commands), 65)
        develop.validate_dogfood_workspace(REPO)

    def test_native_named_cases_member(self):
        name = "cx-native-test-named-cases-test"
        members = tomllib.loads((REPO / "cx.toml").read_text())["workspace"]["members"]
        commands = develop.commands_for("cx", "dogfood", None, offline=True)
        self.assertEqual(commands.count(["cx", "test", "--cpp", "29", "-p", name, "--offline"]), 1)
        manifest = tomllib.loads((REPO / members[name] / "cx.toml").read_text())
        native = manifest["native"]
        self.assertEqual(manifest["package"]["name"], name)
        self.assertEqual(native["kind"], "test")
        self.assertEqual(native["label"], "unit")
        self.assertFalse(native["modules"])
        self.assertEqual(native["sources"], [
            "tests/test_named_cases.cpp", "tests/parameterized_named_fixture.cpp",
            "support/cx/test/parameterized_named_fixture.cpp", "support/cx/test/unit.cpp",
            "support/cx/test/capture_streams.cpp", "support/cx/test/event_listener.cpp",
            "support/cx/test/report.cpp", "support/cx/test/merge.cpp",
            "support/cx/test/junit_report.cpp", "support/cx/test/tap_report.cpp",
            "support/cx/test/jsonl_report.cpp",
        ])
        for source in native["sources"]:
            self.assertTrue((REPO / source).is_file())
        self.assertEqual(len(commands), 65)
        develop.validate_dogfood_workspace(REPO)

    def test_native_test_logging_adapter_member(self):
        name = "cx-native-test-logging-adapter-test"
        members = tomllib.loads((REPO / "cx.toml").read_text())["workspace"]["members"]
        commands = develop.commands_for("cx", "dogfood", None, offline=True)
        self.assertEqual(commands.count(["cx", "test", "--cpp", "29", "-p", name, "--offline"]), 1)
        manifest = tomllib.loads((REPO / members[name] / "cx.toml").read_text())
        native = manifest["native"]
        self.assertEqual(manifest["package"]["name"], name)
        self.assertEqual(native["kind"], "test")
        self.assertEqual(native["label"], "unit")
        self.assertFalse(native["modules"])
        self.assertEqual(native["sources"], [
            "tests/cx_test_logging.cpp", "tests/cx_test_logging_native_main.cpp",
            "support/cx/test/logging.cpp", "support/cx/test/unit.cpp",
            "support/cx/test/capture_streams.cpp", "support/cx/test/event_listener.cpp",
            "support/cx/test/jsonl_report.cpp", "support/cx/logging/logger.cpp",
            "support/cx/logging/sinks.cpp", "support/cx/logging/format.cpp",
        ])
        for source in native["sources"]:
            self.assertTrue((REPO / source).is_file())
        self.assertEqual(len(commands), 65)
        develop.validate_dogfood_workspace(REPO)

    def test_native_process_test_adapter_member(self):
        name = "cx-native-test-process-adapter-test"
        members = tomllib.loads((REPO / "cx.toml").read_text())["workspace"]["members"]
        commands = develop.commands_for("cx", "dogfood", None, offline=True)
        self.assertEqual(commands.count(["cx", "test", "--cpp", "29", "-p", name, "--offline"]), 1)
        manifest = tomllib.loads((REPO / members[name] / "cx.toml").read_text())
        native = manifest["native"]
        self.assertEqual(manifest["package"]["name"], name)
        self.assertEqual(native["kind"], "test")
        self.assertEqual(native["label"], "unit")
        self.assertFalse(native["modules"])
        self.assertEqual(native["sources"], [
            "tests/cx_test_process.cpp", "support/cx/test/process.cpp",
            "support/cx/test/unit.cpp", "support/cx/test/capture_streams.cpp",
            "support/cx/test/event_listener.cpp", "support/cx/test/jsonl_report.cpp",
            "support/cx/app/capture_native.cpp",
        ])
        for source in native["sources"]:
            self.assertTrue((REPO / source).is_file())
        self.assertEqual(len(commands), 65)
        develop.validate_dogfood_workspace(REPO)

    def test_native_test_filter_rules_member(self):
        name = "cx-native-test-filter-rules-test"
        members = tomllib.loads((REPO / "cx.toml").read_text())["workspace"]["members"]
        commands = develop.commands_for("cx", "dogfood", None, offline=True)
        self.assertEqual(commands.count(["cx", "test", "--cpp", "29", "-p", name, "--offline"]), 1)
        manifest = tomllib.loads((REPO / members[name] / "cx.toml").read_text())
        native = manifest["native"]
        self.assertEqual(manifest["package"]["name"], name)
        self.assertEqual(native["kind"], "test")
        self.assertEqual(native["label"], "unit")
        self.assertFalse(native["modules"])
        self.assertEqual(native["sources"], [
            "tests/cx_test_filter.cpp", "support/cx/test/filter.cpp",
            "support/cx/regex/regex_impl.cpp", "support/cx/test/unit.cpp",
            "support/cx/test/capture_streams.cpp", "support/cx/test/event_listener.cpp",
            "support/cx/test/jsonl_report.cpp",
        ])
        for source in native["sources"]:
            self.assertTrue((REPO / source).is_file())
        self.assertEqual(len(commands), 65)
        develop.validate_dogfood_workspace(REPO)

    def test_native_runner_seed_budget_member(self):
        name = "cx-native-test-seed-budget-test"
        members = tomllib.loads((REPO / "cx.toml").read_text())["workspace"]["members"]
        commands = develop.commands_for("cx", "dogfood", None, offline=True)
        self.assertEqual(commands.count(["cx", "test", "--cpp", "29", "-p", name, "--offline"]), 1)
        manifest = tomllib.loads((REPO / members[name] / "cx.toml").read_text())
        native = manifest["native"]
        self.assertEqual(manifest["package"]["name"], name)
        self.assertEqual(native["kind"], "test")
        self.assertEqual(native["label"], "unit")
        self.assertFalse(native["modules"])
        self.assertEqual(native["sources"], [
            "tests/cx_test_seed_cancel.cpp", "support/cx/test/parallel.cpp",
            "support/cx/test/unit.cpp", "support/cx/test/capture_streams.cpp",
            "support/cx/test/event_listener.cpp", "support/cx/test/report.cpp",
            "support/cx/test/merge.cpp", "support/cx/test/junit_report.cpp",
            "support/cx/test/tap_report.cpp", "support/cx/test/jsonl_report.cpp",
        ])
        for source in native["sources"]:
            self.assertTrue((REPO / source).is_file())
        self.assertEqual(len(commands), 65)
        develop.validate_dogfood_workspace(REPO)

    def test_native_parallel_runner_member(self):
        name = "cx-native-test-parallel-runner-test"
        members = tomllib.loads((REPO / "cx.toml").read_text())["workspace"]["members"]
        commands = develop.commands_for("cx", "dogfood", None, offline=True)
        self.assertEqual(commands.count(["cx", "test", "--cpp", "29", "-p", name, "--offline"]), 1)
        manifest = tomllib.loads((REPO / members[name] / "cx.toml").read_text())
        native = manifest["native"]
        self.assertEqual(manifest["package"]["name"], name)
        self.assertEqual(native["kind"], "test")
        self.assertEqual(native["label"], "unit")
        self.assertFalse(native["modules"])
        self.assertEqual(native["sources"], [
            "tests/cx_test_parallel.cpp", "support/cx/test/parallel.cpp",
            "support/cx/test/unit.cpp", "support/cx/test/capture_streams.cpp",
            "support/cx/test/event_listener.cpp", "support/cx/test/jsonl_report.cpp",
        ])
        for source in native["sources"]:
            self.assertTrue((REPO / source).is_file())
        self.assertEqual(len(commands), 65)
        develop.validate_dogfood_workspace(REPO)

    def test_registry_fixture_members(self):
        expected = {
            "cx-native-test-table-names-test": "tests/cx_test_table_names.cpp",
            "cx-native-test-parameterized-fixture-test": "tests/cx_test_parameterized_fixture_lifecycle.cpp",
            "cx-native-test-tap-utf8-test": "tests/cx_test_tap_skip_utf8.cpp",
        }
        members = tomllib.loads((REPO / "cx.toml").read_text())["workspace"]["members"]
        commands = develop.commands_for("cx", "dogfood", None, offline=True)
        for member, source in expected.items():
            self.assertEqual(commands.count(["cx", "test", "--cpp", "29", "-p", member, "--offline"]), 1)
            manifest = tomllib.loads((REPO / members[member] / "cx.toml").read_text())
            self.assertEqual(manifest["package"]["name"], member)
            self.assertEqual(manifest["native"]["kind"], "test")
            self.assertEqual(manifest["native"]["label"], "unit")
            self.assertFalse(manifest["native"]["modules"])
            self.assertIn(source, manifest["native"]["sources"])
            for declared in manifest["native"]["sources"]:
                self.assertTrue((REPO / declared).is_file())

    def test_runner_ownership_and_setup_members(self):
        expected = {
            "cx-native-test-setup-failure-gate-test": "tests/cx_test_setup_failure_gate.cpp",
            "cx-native-test-parameterized-owned-range-test": "tests/cx_test_parameterized_owned_range.cpp",
        }
        members = tomllib.loads((REPO / "cx.toml").read_text())["workspace"]["members"]
        commands = develop.commands_for("cx", "dogfood", None, offline=True)
        for member, source in expected.items():
            self.assertEqual(commands.count(["cx", "test", "--cpp", "29", "-p", member, "--offline"]), 1)
            manifest = tomllib.loads((REPO / members[member] / "cx.toml").read_text())
            native = manifest["native"]
            self.assertEqual(native["kind"], "test")
            self.assertEqual(native["label"], "unit")
            self.assertEqual(native["sources"], [source, "support/cx/test/unit.cpp", "support/cx/test/capture_streams.cpp"])
            for declared in native["sources"]:
                self.assertTrue((REPO / declared).is_file())
        self.assertEqual(len(commands), 65)
        develop.validate_dogfood_workspace(REPO)

    def test_runner_temporary_parallel_and_grouped_report_members(self):
        expected = {
            "cx-native-test-temporary-lifecycle-test":
                ["tests/cx_test_temporary.cpp", "support/cx/test/temporary.cpp"],
            "cx-native-test-parallel-filter-snapshot-test":
                ["tests/cx_test_parallel_filter_snapshot.cpp", "support/cx/test/parallel.cpp"],
            "cx-native-test-grouped-cancellation-test":
                ["tests/cx_test_grouped_cancellation_points.cpp",
                 "support/cx/test/junit_report.cpp", "support/cx/test/tap_report.cpp"],
        }
        members = tomllib.loads((REPO / "cx.toml").read_text())["workspace"]["members"]
        commands = develop.commands_for("cx", "dogfood", None, offline=True)
        for member, sources in expected.items():
            self.assertEqual(commands.count(["cx", "test", "--cpp", "29", "-p", member, "--offline"]), 1)
            native = tomllib.loads((REPO / members[member] / "cx.toml").read_text())["native"]
            self.assertEqual(native["kind"], "test")
            self.assertEqual(native["label"], "unit")
            self.assertEqual(native["sources"], sources + ["support/cx/test/unit.cpp", "support/cx/test/capture_streams.cpp"])
            for declared in native["sources"]:
                self.assertTrue((REPO / declared).is_file())
        self.assertEqual(len(commands), 65)
        develop.validate_dogfood_workspace(REPO)

    def test_named_label_listener_and_link_metadata_members(self):
        expected = {
            "cx-native-test-named-label-encoding-test": (
                ["tests/cx_test_named_label_encoding.cpp", "support/cx/test/named_case_filter.cpp",
                 "support/cx/test/filter.cpp", "support/cx/regex/regex_impl.cpp",
                 "support/cx/test/unit.cpp", "support/cx/test/capture_streams.cpp"], ["support"]),
            "cx-native-test-parallel-listener-test": (
                ["tests/cx_test_parallel_listener_contract.cpp", "support/cx/test/parallel.cpp",
                 "support/cx/test/event_listener.cpp", "support/cx/test/jsonl_report.cpp",
                 "support/cx/test/unit.cpp", "support/cx/test/capture_streams.cpp"], ["support"]),
            "cx-native-named-link-metadata-test":
                (["tests/native_named_link_metadata.cpp"], ["src", "support", "third_party/include"]),
        }
        members = tomllib.loads((REPO / "cx.toml").read_text())["workspace"]["members"]
        commands = develop.commands_for("cx", "dogfood", None, offline=True)
        for member, (sources, includes) in expected.items():
            self.assertEqual(commands.count(["cx", "test", "--cpp", "29", "-p", member, "--offline"]), 1)
            native = tomllib.loads((REPO / members[member] / "cx.toml").read_text())["native"]
            self.assertEqual(native["kind"], "test")
            self.assertEqual(native["label"], "unit")
            self.assertEqual(native["sources"], sources)
            self.assertEqual(native["common"]["includes"], includes)
            for declared in native["sources"]:
                self.assertTrue((REPO / declared).is_file())
        self.assertEqual(len(commands), 65)
        develop.validate_dogfood_workspace(REPO)

    def test_property_cancellation_and_workspace_report_members(self):
        expected = {
            "cx-native-test-property-cancellation-test": (
                ["tests/cx_test_property_cancellation.cpp", "support/cx/test/unit.cpp",
                 "support/cx/test/capture_streams.cpp"], ["support"]),
            "cx-native-test-workspace-reports-test": (
                ["tests/native_workspace_test_reports.cpp", "src/native_workspace_test_reports.cpp",
                 "support/cx/test/merge.cpp", "support/cx/test/report.cpp",
                 "support/cx/test/junit_report.cpp", "support/cx/test/tap_report.cpp",
                 "support/cx/test/jsonl_report.cpp"], ["src", "support", "third_party/include"]),
        }
        members = tomllib.loads((REPO / "cx.toml").read_text())["workspace"]["members"]
        commands = develop.commands_for("cx", "dogfood", None, offline=True)
        for member, (sources, includes) in expected.items():
            self.assertEqual(commands.count(["cx", "test", "--cpp", "29", "-p", member, "--offline"]), 1)
            manifest = tomllib.loads((REPO / members[member] / "cx.toml").read_text())
            native = manifest["native"]
            if member == "cx-native-test-workspace-reports-test":
                self.assertEqual(manifest["dependencies"], {"cx-test": "workspace"})
            self.assertEqual(native["kind"], "test")
            self.assertEqual(native["label"], "unit")
            self.assertEqual(native["sources"], sources)
            self.assertEqual(native["common"]["includes"], includes)
            for declared in native["sources"]:
                self.assertTrue((REPO / declared).is_file())
        self.assertEqual(len(commands), 65)
        develop.validate_dogfood_workspace(REPO)

    def test_native_test_component_plan_member(self):
        member = "cx-native-test-component-plan-test"
        members = tomllib.loads((REPO / "cx.toml").read_text())["workspace"]["members"]
        commands = develop.commands_for("cx", "dogfood", None, offline=True)
        self.assertEqual(commands.count(["cx", "test", "--cpp", "29", "-p", member, "--offline"]), 1)
        native = tomllib.loads((REPO / members[member] / "cx.toml").read_text())["native"]
        self.assertEqual(native["kind"], "test")
        self.assertEqual(native["label"], "unit")
        self.assertEqual(native["sources"], ["tests/native_test_component_plan.cpp", "src/native_test_component_plan.cpp"] +
                         ["support/cx/test/" + source + ".cpp" for source in
                          ["runner_main", "unit", "capture_streams", "report", "merge", "junit_report", "tap_report", "jsonl_report"]])
        for declared in native["sources"]:
            self.assertTrue((REPO / declared).is_file())
        self.assertEqual(len(commands), 65)
        develop.validate_dogfood_workspace(REPO)

    def test_core_registry_and_runner_main_members(self):
        core = ["support/cx/test/unit.cpp", "support/cx/test/capture_streams.cpp"]
        expected = {
            "cx-native-test-core-registry-test": ["tests/cx_test_unit.cpp"] + core,
            "cx-native-test-runner-main-test":
                ["tests/cx_test_runner_main.cpp", "support/cx/test/runner_main.cpp"] + core +
                ["support/cx/test/" + name + ".cpp" for name in
                 ["report", "merge", "junit_report", "tap_report", "jsonl_report"]],
        }
        members = tomllib.loads((REPO / "cx.toml").read_text())["workspace"]["members"]
        commands = develop.commands_for("cx", "dogfood", None, offline=True)
        for member, sources in expected.items():
            self.assertEqual(commands.count(["cx", "test", "--cpp", "29", "-p", member, "--offline"]), 1)
            native = tomllib.loads((REPO / members[member] / "cx.toml").read_text())["native"]
            self.assertEqual(native["kind"], "test")
            self.assertEqual(native["label"], "unit")
            self.assertEqual(native["sources"], sources)
            self.assertEqual(native["common"]["includes"], ["support"])
            for declared in native["sources"]:
                self.assertTrue((REPO / declared).is_file())
        self.assertEqual(len(commands), 65)
        develop.validate_dogfood_workspace(REPO)

    def test_jsonl_listener_and_report_format_members(self):
        formats = ["support/cx/test/" + x + ".cpp" for x in
                   ["report", "merge", "junit_report", "tap_report", "jsonl_report"]]
        expected = {
            "cx-native-test-jsonl-event-suite-test":
                ["tests/cx_test_jsonl_event_main.cpp", "tests/test_jsonl_report.cpp",
                 "tests/event_listener.cpp", "support/cx/test/event_listener.cpp",
                 "support/cx/test/runner_main.cpp", "support/cx/test/unit.cpp",
                 "support/cx/test/capture_streams.cpp"] + formats,
            "cx-native-test-report-formats-test": ["tests/cx_test_report.cpp"] + formats,
        }
        members = tomllib.loads((REPO / "cx.toml").read_text())["workspace"]["members"]
        commands = develop.commands_for("cx", "dogfood", None, offline=True)
        for member, sources in expected.items():
            self.assertEqual(commands.count(["cx", "test", "--cpp", "29", "-p", member, "--offline"]), 1)
            manifest = tomllib.loads((REPO / members[member] / "cx.toml").read_text())
            native = manifest["native"]
            if member == "cx-native-test-report-formats-test":
                self.assertEqual(manifest["dependencies"], {"cx-test": "workspace"})
            self.assertEqual(native["kind"], "test")
            self.assertEqual(native["label"], "unit")
            self.assertEqual(native["sources"], sources)
            self.assertEqual(native["common"]["includes"], ["support"])
            for declared in native["sources"]:
                self.assertTrue((REPO / declared).is_file())
        self.assertEqual(len(commands), 65)
        develop.validate_dogfood_workspace(REPO)

    def test_logging_stream_and_async_cancel_members(self):
        expected = {
            "cx-native-logging-stream-exception-test":
                ["tests/logging_stream_exception.cpp", "support/cx/logging/sinks.cpp",
                 "support/cx/logging/format.cpp", "support/cx/logging/reconfigurable_sink.cpp"],
            "cx-native-logging-async-cancel-barrier-test":
                ["tests/logging_async_cancel_barrier.cpp", "support/cx/logging/async_sink.cpp"],
        }
        members = tomllib.loads((REPO / "cx.toml").read_text())["workspace"]["members"]
        commands = develop.commands_for("cx", "dogfood", None, offline=True)
        for member, sources in expected.items():
            self.assertEqual(commands.count(["cx", "test", "--cpp", "29", "-p", member, "--offline"]), 1)
            native = tomllib.loads((REPO / members[member] / "cx.toml").read_text())["native"]
            self.assertEqual(native["kind"], "test")
            self.assertEqual(native["label"], "unit")
            self.assertEqual(native["sources"], sources)
            self.assertEqual(native["common"]["includes"], ["support"])
            for declared in native["sources"]:
                self.assertTrue((REPO / declared).is_file())
        self.assertEqual(len(commands), 65)
        develop.validate_dogfood_workspace(REPO)

    def test_core_buffer_and_app_argument_members(self):
        expected = {
            "cx-native-core-buffer-ownership-test": "tests/core_buffer.cpp",
            "cx-native-app-argument-contract-test": "tests/core_app_arguments.cpp",
        }
        members = tomllib.loads((REPO / "cx.toml").read_text())["workspace"]["members"]
        commands = develop.commands_for("cx", "dogfood", None, offline=True)
        for member, source in expected.items():
            self.assertEqual(commands.count(["cx", "test", "--cpp", "29", "-p", member, "--offline"]), 1)
            native = tomllib.loads((REPO / members[member] / "cx.toml").read_text())["native"]
            self.assertEqual(native["kind"], "test")
            self.assertEqual(native["label"], "unit")
            self.assertEqual(native["sources"], [source])
            self.assertEqual(native["common"]["includes"], ["support"])
            self.assertTrue((REPO / source).is_file())
        self.assertEqual(len(commands), 65)
        develop.validate_dogfood_workspace(REPO)

    def test_api_query_and_capnp_model_numbering_members(self):
        expected = {
            "cx-native-api-repeated-query-test":
                ["tests/api_typed_repeated_query.cpp", "support/cx/http/query_impl.cpp"],
            "cx-native-capnp-model-field-numbering-test":
                ["tests/capnp_model_field_numbering.cpp", "support/cx/model/capnp_schema.cpp",
                 "support/cx/model/capnp_schema_emit.cpp"],
        }
        members = tomllib.loads((REPO / "cx.toml").read_text())["workspace"]["members"]
        commands = develop.commands_for("cx", "dogfood", None, offline=True)
        for member, sources in expected.items():
            self.assertEqual(commands.count(["cx", "test", "--cpp", "29", "-p", member, "--offline"]), 1)
            native = tomllib.loads((REPO / members[member] / "cx.toml").read_text())["native"]
            self.assertEqual(native["kind"], "test")
            self.assertEqual(native["label"], "unit")
            self.assertEqual(native["sources"], sources)
            self.assertEqual(native["common"]["includes"], ["support", "examples/core-next/compat"])
            for source in sources:
                self.assertTrue((REPO / source).is_file())
        self.assertEqual(len(commands), 65)
        develop.validate_dogfood_workspace(REPO)

    def test_ipc_request_and_analyzer_phi_members(self):
        expected = {
            "cx-native-ipc-request-state-test": (
                ["tests/ipc_request_state.cpp", "support/cx/ipc/request_state.cpp", "support/cx/ipc/frame.cpp"], ["support"]),
            "cx-native-analyzer-phi-edge-test": (
                ["tests/cxanalyzer_phi_edge_query.cpp", "support/cx/analyzer/phi_edge_query.cpp"],
                ["support", "third_party/include"]),
        }
        members = tomllib.loads((REPO / "cx.toml").read_text())["workspace"]["members"]
        commands = develop.commands_for("cx", "dogfood", None, offline=True)
        for member, (sources, includes) in expected.items():
            self.assertEqual(commands.count(["cx", "test", "--cpp", "29", "-p", member, "--offline"]), 1)
            native = tomllib.loads((REPO / members[member] / "cx.toml").read_text())["native"]
            self.assertEqual(native["kind"], "test")
            self.assertEqual(native["label"], "unit")
            self.assertEqual(native["sources"], sources)
            self.assertEqual(native["common"]["includes"], includes)
            for source in sources:
                self.assertTrue((REPO / source).is_file())
        self.assertEqual(len(commands), 65)
        develop.validate_dogfood_workspace(REPO)

    def test_scheduler_and_cancelled_report_members(self):
        expected = {
            "cx-native-ready-graph-dependencies-test": "tests/ready_graph_dependencies.cpp",
            "cx-native-ready-graph-nested-jobs-test": "tests/ready_graph_nested_jobs.cpp",
            "cx-native-test-cancelled-summary-test": "tests/cx_test_cancelled_summary.cpp",
        }
        members = tomllib.loads((REPO / "cx.toml").read_text())["workspace"]["members"]
        commands = develop.commands_for("cx", "dogfood", None, offline=True)
        for member, source in expected.items():
            self.assertEqual(commands.count(["cx", "test", "--cpp", "29", "-p", member, "--offline"]), 1)
            manifest = tomllib.loads((REPO / members[member] / "cx.toml").read_text())
            self.assertEqual(manifest["package"]["name"], member)
            native = manifest["native"]
            self.assertEqual(native["kind"], "test")
            self.assertEqual(native["label"], "unit")
            self.assertFalse(native["modules"])
            self.assertIn(source, native["sources"])
            if member.startswith("cx-native-ready-graph"):
                self.assertIn("src/runtime/cxabi.cpp", native["sources"])
                self.assertIn("src/runtime/cxrt.cpp", native["sources"])
            else:
                self.assertIn("support/cx/test/report.cpp", native["sources"])
                self.assertIn("support/cx/test/unit.cpp", native["sources"])
            for declared in native["sources"]:
                self.assertTrue((REPO / declared).is_file(), declared)
        develop.validate_dogfood_workspace(REPO)

    def test_dogfood_preflight_rejects_stale_member(self):
        with tempfile.TemporaryDirectory(prefix="cx-dogfood-plan-") as temp:
            workspace = Path(temp)
            members = tomllib.loads((REPO / "cx.toml").read_text())["workspace"]["members"]
            scheduled = (*develop.DOGFOOD_BUILDS, *develop.DOGFOOD_TESTS)
            for name in scheduled:
                declared = workspace / members[name] / "cx.toml"
                declared.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(REPO / members[name] / "cx.toml", declared)

            def declare(skip=None):
                (workspace / "cx.toml").write_text(
                    "[workspace.members]\n" + "".join(f'{name} = {json.dumps(members[name])}\n'
                                                     for name in scheduled if name != skip))

            def plan(*flags):
                return subprocess.run([sys.executable, str(REPO / "tools/develop.py"),
                    "--action", "dogfood", "--cx", sys.executable, "--sdk", temp,
                    "--workspace", temp, *flags], capture_output=True, text=True, check=False)

            declare()
            valid = plan("--plan", "--offline")
            self.assertEqual(valid.returncode, 0, valid.stderr)
            report = json.loads(valid.stdout)
            self.assertFalse(report["executed"])
            self.assertEqual(len(report["commands"]), len(scheduled))
            name = develop.DOGFOOD_TESTS[-1]
            declare(skip=name)
            missing = plan("--plan")
            self.assertEqual(missing.returncode, 2)
            self.assertFalse(missing.stdout)
            self.assertIn(name, missing.stderr)
            declare()
            manifest = workspace / members[name] / "cx.toml"
            original = manifest.read_text()
            manifest.unlink()
            no_manifest = plan("--plan")
            self.assertEqual(no_manifest.returncode, 2)
            self.assertFalse(no_manifest.stdout)
            self.assertIn("manifest missing", no_manifest.stderr)
            manifest.write_text(original.replace('kind = "test"', 'kind = "app"'))
            wrong_kind = plan("--plan")
            self.assertEqual(wrong_kind.returncode, 2)
            self.assertFalse(wrong_kind.stdout)
            self.assertIn("must be a native test", wrong_kind.stderr)
            # Same preflight before execution: sys.executable is never invoked
            # as a fake CX command for a malformed workspace.
            rejected_execute = plan()
            self.assertEqual(rejected_execute.returncode, 2)
            self.assertNotIn("Running:", rejected_execute.stdout)
            manifest.write_text('native = "invalid"\n')
            malformed_kind = plan("--plan")
            self.assertEqual(malformed_kind.returncode, 2)
            self.assertIn("must be a native test", malformed_kind.stderr)
            manifest.write_text(original)
            (workspace / "cx.toml").write_text('workspace = 42\n')
            malformed_workspace = plan("--plan")
            self.assertEqual(malformed_workspace.returncode, 2)
            self.assertIn("explicit workspace.members", malformed_workspace.stderr)

    def test_specific_action(self):
        self.assertEqual(develop.commands_for("cx", "test", "cxlint"),
                         [["cx", "check", "--cpp", "29", "--strict", "-p", "cxlint"],
                          ["cx", "test", "--cpp", "29", "--strict", "-p", "cxlint"]])

    def test_fmt_contract(self):
        self.assertEqual(develop.commands_for("cx", "fmt", "cxlint"),
                         [["cx", "fmt", "--check", "-p", "cxlint"]])

    def test_stops_on_failure(self):
        args = ["develop.py", "--action", "dogfood", "--cx", sys.executable,
                "--sdk", str(REPO), "--workspace", str(REPO)]
        with patch.object(sys, "argv", args), patch.object(develop.subprocess, "run") as run:
            run.side_effect = subprocess.CalledProcessError(7, ["cx"])
            self.assertEqual(develop.main(), 7)
            run.assert_called_once()
            self.assertEqual(run.call_args.kwargs["env"]["CX_ACTIVE_SDK"], str(REPO))


if __name__ == "__main__":
    unittest.main()
