# SPDX-License-Identifier: Apache-2.0
"""Compare the two downloaded consumer reports from a single CI run."""
import argparse
import json
from pathlib import Path


def compare(folder, hosted):
    reports = [json.loads((folder / f"report-{host}.json").read_bytes())
               for host in ("linux", "windows")]
    linux, windows = reports
    for host, report in zip(("Linux", "Windows"), reports):
        if not report["host"].startswith(host) or report["machine"].lower() not in ("x86_64", "amd64"):
            raise ValueError(f"unexpected {host} target")
        required = {"named", "mixed", "strict_arithmetic", "model", "transfer", "reference"}
        if hosted:
            required.update({"offline_consumer", "offline_module", "cxc_arithmetic", "reflection"})
            if not report["installed"] or sorted(report["skipped"]) != ([] if host == "Linux" else ["Lean"]):
                raise ValueError(f"incomplete {host} SDK replay")
        if not required <= report["checks"].keys() or report["arithmetic"]["operations"] != 393216:
            raise ValueError(f"incomplete {host} Core suite")
        expected = {"host", "wide-int"}
        if host == "Linux":
            expected.add("Lean")
        if hosted:
            expected.add("CXC")
        if set(report["arithmetic"]["compared"]) != expected:
            raise ValueError(f"missing {host} arithmetic comparison")
    if linux["inputs"] != windows["inputs"]:
        raise ValueError("SDK headers, catalogue, or JSON dependency differ across platforms")
    if linux["arithmetic"]["sha256"] != windows["arithmetic"]["sha256"]:
        raise ValueError("arithmetic table mismatch across platforms")
    print("Identical Core inputs and 393216 arithmetic results:", linux["arithmetic"]["sha256"])


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("folder", type=Path)
    parser.add_argument("--hosted", action="store_true")
    options = parser.parse_args()
    compare(options.folder, options.hosted)
