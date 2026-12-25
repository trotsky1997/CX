#!/usr/bin/env python3
"""Local CI metadata contract; never invokes CX or dispatches a workflow."""
import argparse
from pathlib import Path
import shlex
import unittest

import yaml


class IncrementalWorkflowRegistration(unittest.TestCase):
    workspace: Path
    workflow: Path

    def test_dogfood_requires_explicit_native_driver_and_sdk(self):
        # BaseLoader preserves the YAML 1.2 workflow key "on" without
        # interpreting it as a YAML 1.1 boolean.
        definition = yaml.load(self.workflow.read_text(), Loader=yaml.BaseLoader)
        inputs = definition["on"]["workflow_dispatch"]["inputs"]
        self.assertEqual(inputs["cx_executable"]["required"], "true")
        self.assertEqual(inputs["sdk_directory"]["required"], "true")
        self.assertIn("built from this checkout", inputs["cx_executable"]["description"])
        steps = definition["jobs"]["native-workspace"]["steps"]
        for script in ("native_named_lookup_incremental_cli.py", "native_named_link_retry_cli.py",
                       "native_module_interface_incremental_cli.py", "native_strict_report_cli.py",
                       "native_workspace_locked_cli.py", "native_dev_lock_split_cli.py",
                       "native_feature_lock_cli.py", "native_local_dependency_edit_cli.py",
                       "cps_actual_archive_install_cli.py", "cps_actual_link_closure_cli.py",
                       "cps_local_version_precedence_cli.py", "cps_local_platform_selection_cli.py",
                       "cli_manifest_build_cli.py", "tensor_graph_shape_index_cli.py",
                       "native_workspace_manifest_selection_cli.py",
                       "native_manifest_config_origin_cli.py",
                       "native_local_update_why_cli.py",
                       "cps_local_configuration_consumer_cli.py",
                       "native_local_clean_cli.py",
                       "native_app_resource_staging_cli.py",
                       "native_generated_source_chain_cli.py",
                       "native_registered_runner_cli.py",
                       "native_test_build_failure_cli.py",
                       "cps_resource_ownership_query_cli.py"):
            relative = "tests/" + script
            matches = [step for step in steps if relative in step.get("run", "")]
            self.assertEqual(len(matches), 1, script)
            self.assertTrue((self.workspace / relative).is_file(), script)
            step = matches[0]
            self.assertEqual(step["if"], "inputs.action == 'dogfood'")
            self.assertEqual(step["shell"], "bash")
            self.assertEqual(step["env"], {
                "CX_EXECUTABLE": "${{ inputs.cx_executable }}",
                "CX_ACTIVE_SDK": "${{ inputs.sdk_directory }}",
            })
            self.assertEqual(shlex.split(step["run"]),
                             ["python3", relative, "--cx", "$CX_EXECUTABLE"])
            self.assertNotIn("continue-on-error", step)


if __name__ == "__main__":
    root = Path(__file__).resolve().parents[1]
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--workspace", type=Path, default=root)
    parser.add_argument("--workflow", type=Path)
    args = parser.parse_args()
    IncrementalWorkflowRegistration.workspace = args.workspace
    IncrementalWorkflowRegistration.workflow = args.workflow or args.workspace / ".github/workflows/native-workspace.yml"
    unittest.main(argv=[__file__])
