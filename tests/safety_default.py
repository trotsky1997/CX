#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Behavioral regression for bare `cx safety` policy inspection and explicit safety actions."""

import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]

CXRT_TOML = """[package]
name = "cxrt"
version = "0.1.0"
cpp = 29

[toolchain]
compiler = "cxc"
channel = "preview"

[requires]
reflection = true
contracts = true
proposals = ["P2688R7", "P2841R7", "P2996R13", "P3097R3"]

[safety]
mode = "strict"
unsafe = "categorized"

[safety.audit]
require_safety_comment = true
max_unsafe_blocks = 11

[native]
modules = true
reproducible = true
kind = "static"
output = "libcxrt.a"
sources = ["src/runtime/cxrt.cpp"]

[native.common]
defines = ["NOMINMAX", "WIN32_LEAN_AND_MEAN"]
flags = ["-Wall", "-Wextra", "-Wpedantic"]

[native.target.windows-x64-gnu.common]
defines = ["_WIN32_WINNT=0x0A00", "WINVER=0x0A00"]

[native.release]
flags = ["-Os", "-g0", "-ffunction-sections", "-fdata-sections", "-fvisibility-inlines-hidden"]
defines = ["NDEBUG"]
"""

CXABI_TOML = """[package]
name = "cxabi"
version = "0.1.0"
cpp = 29

[toolchain]
compiler = "cxc"
channel = "preview"

[requires]
reflection = true
contracts = true
proposals = ["P2688R7", "P2841R7", "P2996R13", "P3097R3"]

[dependencies]
cxrt = "workspace"

[safety]
mode = "strict"
unsafe = "categorized"

[safety.audit]
require_safety_comment = true
max_unsafe_blocks = 2

[native]
modules = true
reproducible = true
kind = "static"
output = "libcxabi.a"
sources = ["src/runtime/cxabi.cpp"]

[native.common]
defines = ["NOMINMAX", "WIN32_LEAN_AND_MEAN"]
flags = ["-Wall", "-Wextra", "-Wpedantic"]

[native.target.windows-x64-gnu.common]
defines = ["_WIN32_WINNT=0x0A00", "WINVER=0x0A00"]

[native.release]
flags = ["-Os", "-g0", "-ffunction-sections", "-fdata-sections", "-fvisibility-inlines-hidden"]
defines = ["NDEBUG"]
"""

CXRT_CPP = """int cxrt_status() {
    return 0;
}
"""

CXABI_CPP = """int cxabi_read(int *ptr) {
    // SAFETY: fixture function is only called with a live local object address.
    [[cx::unsafe("pointer_deref")]] {
        return *ptr;
    }
}
"""


def write_workspace_fixture(ws: Path) -> None:
    (ws / "packages/cxrt").mkdir(parents=True)
    (ws / "packages/cxabi").mkdir(parents=True)
    (ws / "src/runtime").mkdir(parents=True)
    (ws / "cx.toml").write_text(
        '[workspace]\ndefault = "cxabi"\n\n[workspace.members]\n'
        'cxrt = "packages/cxrt"\ncxabi = "packages/cxabi"\n',
        encoding="utf-8",
    )
    (ws / "packages/cxrt/cx.toml").write_text(CXRT_TOML, encoding="utf-8")
    (ws / "packages/cxabi/cx.toml").write_text(CXABI_TOML, encoding="utf-8")
    (ws / "src/runtime/cxrt.cpp").write_text(CXRT_CPP, encoding="utf-8")
    (ws / "src/runtime/cxabi.cpp").write_text(CXABI_CPP, encoding="utf-8")


def write_legacy_fixture(directory: Path) -> None:
    (directory / "src").mkdir(parents=True)
    (directory / "cx.toml").write_text(
        '[package]\nname = "leg"\nversion = "0.1.0"\ncpp = 23\n\n'
        '[safety]\nmode = "legacy"\nconversions = "warn"\n',
        encoding="utf-8",
    )
    (directory / "src/main.cpp").write_text("int main() { return 0; }\n", encoding="utf-8")


def write_blocker_fixture(directory: Path) -> None:
    (directory / "src").mkdir(parents=True)
    (directory / "cx.toml").write_text(
        '[package]\nname = "blocked"\nversion = "0.1.0"\ncpp = 23\n\n'
        '[safety]\nmode = "strict"\nbounds = "proof"\n',
        encoding="utf-8",
    )
    (directory / "src/main.cpp").write_text("int main() { return 0; }\n", encoding="utf-8")


def write_ci_fixture(directory: Path) -> None:
    (directory / "src").mkdir(parents=True)
    (directory / "cx.toml").write_text(
        '[package]\nname = "ci-pkg"\nversion = "0.1.0"\ncpp = 23\n\n'
        '[safety]\nmode = "strict"\nunsafe = "categorized"\n\n'
        "[safety.audit]\nrequire_safety_comment = true\nmax_unsafe_blocks = 1\n",
        encoding="utf-8",
    )
    (directory / "src/main.cpp").write_text("int main() { return 0; }\n", encoding="utf-8")


def exercise(args, tmp: Path) -> dict:
    cx = args.cx.resolve(strict=True)
    baseline = args.baseline_cx.resolve(strict=True) if args.baseline_cx else None
    env = {k: v for k, v in os.environ.items() if not k.startswith("CX_")}
    env.update(
        CX_SDK_STORE=str(tmp / "sdk"),
        CX_TARGET_STORE=str(tmp / "targets"),
        NO_COLOR="1",
        PYTHONDONTWRITEBYTECODE="1",
    )
    if args.cxc:
        env["CX_CXC"] = str(args.cxc.resolve(strict=True))

    validator = None
    if args.validate:
        from jsonschema import Draft202012Validator

        schema = json.loads((ROOT / "schema/automation.schema.json").read_bytes())
        Draft202012Validator.check_schema(schema)
        validator = Draft202012Validator(schema)

    ws = tmp / "ws"
    write_workspace_fixture(ws)
    legacy = tmp / "legacy"
    write_legacy_fixture(legacy)
    blocked = tmp / "blocked"
    write_blocker_fixture(blocked)
    ci_pkg = tmp / "ci-pkg"
    write_ci_fixture(ci_pkg)

    checks = []

    def run_raw(binary: Path, cmd: list[str], cwd: Path, expected_status: int):
        proc = subprocess.run(
            [str(binary), *cmd],
            cwd=cwd,
            env=env,
            capture_output=True,
            text=True,
            timeout=180,
        )
        if proc.returncode != expected_status:
            raise AssertionError(
                f"{binary.name} {cmd!r} exited {proc.returncode}, expected {expected_status}\n"
                f"STDOUT:\n{proc.stdout[-800:]}\nSTDERR:\n{proc.stderr[-800:]}"
            )
        return proc

    def run_json(binary: Path, cmd: list[str], cwd: Path, expected_status: int, validate: bool = True):
        proc = run_raw(binary, cmd, cwd, expected_status)
        try:
            data = json.loads(proc.stdout)
        except ValueError as err:
            raise AssertionError(
                f"{binary.name} {cmd!r} did not emit valid JSON:\n{proc.stdout[:800]}"
            ) from err
        if validate and validator is not None:
            errors = list(validator.iter_errors(data))
            if errors:
                raise AssertionError(
                    f"{binary.name} {cmd!r} failed automation schema validation at "
                    f"{errors[0].json_path}: {errors[0].message}"
                )
        checks.append({"binary": binary.name, "cmd": cmd, "exitCode": proc.returncode,
                       "format": data.get("format")})
        return data, proc

    bare_json_cmd = [
        "safety", "--package", "cxabi", "--compiler", "cxc", "--release", "--offline", "--json", "-j2"
    ]
    bare_human_cmd = [
        "safety", "--package", "cxabi", "--compiler", "cxc", "--release", "--offline", "-j2"
    ]
    audit_json_cmd = [
        "safety", "audit", "--package", "cxabi", "--compiler", "cxc", "--release", "--offline", "--json", "-j2"
    ]
    audit_human_cmd = [
        "safety", "audit", "--package", "cxabi", "--compiler", "cxc", "--release", "--offline", "-j2"
    ]
    report_json_cmd = [
        "safety", "report", "--package", "cxabi", "--compiler", "cxc", "--release", "--offline", "--json", "-j2"
    ]

    # 1. Real baseline red case (if provided).
    baseline_verified = False
    if baseline is not None:
        red_json, red_proc = run_json(baseline, bare_json_cmd, ws, expected_status=1, validate=True)
        assert red_json["format"] == "cx-error/1", red_json
        assert red_json["error"]["code"] == "error", red_json
        assert "json.exception.type_error.305" in red_json["error"]["message"], red_json
        assert "cannot use operator[] with a string argument with array" in red_json["error"]["message"], red_json
        assert "json.exception.type_error.305" in red_proc.stderr, red_proc.stderr

        red_human = run_raw(baseline, bare_human_cmd, ws, expected_status=1)
        assert "json.exception.type_error.305" in red_human.stderr, red_human.stderr
        assert red_human.stdout == "", red_human.stdout

        # Explicit audit still worked on the baseline in the same fixture.
        base_audit, _ = run_json(baseline, audit_json_cmd, ws, expected_status=0, validate=True)
        assert base_audit["format"] == "cx-safety-evidence/1" and base_audit["ok"], base_audit
        baseline_verified = True

    # 2. Fixed binary: bare `cx safety` JSON on strict workspace.
    policy_json, policy_proc = run_json(cx, bare_json_cmd, ws, expected_status=0)
    assert policy_proc.stderr == "", policy_proc.stderr
    assert policy_json["format"] == "cx-safety-policy/1", policy_json
    assert policy_json["schema"] == 1, policy_json
    assert policy_json["semanticChecks"] is True, policy_json
    assert policy_json["completeMemorySafetyProof"] is False, policy_json
    assert policy_json["blockers"] == [], policy_json
    assert policy_json["modes"] == {"cxabi": "strict", "cxrt": "strict"}, policy_json
    assert isinstance(policy_json["rules"], list) and len(policy_json["rules"]) == 12, policy_json["rules"]
    assert {row["package"] for row in policy_json["rules"]} == {"cxabi", "cxrt"}
    assert policy_json["policies"]["cxabi"] == {
        "mode": "strict",
        "guarantee": "native",
        "unsafe": "categorized",
        "deny_new_unsafe": False,
        "require_safety_comment": True,
        "deny_unreviewed_unsafe": False,
        "max_unsafe_blocks": 2,
    }, policy_json["policies"]
    assert policy_json["policies"]["cxrt"] == {
        "mode": "strict",
        "guarantee": "native",
        "unsafe": "categorized",
        "deny_new_unsafe": False,
        "require_safety_comment": True,
        "deny_unreviewed_unsafe": False,
        "max_unsafe_blocks": 11,
    }, policy_json["policies"]

    # 3. Fixed binary: bare `cx safety` human output on strict workspace.
    human = run_raw(cx, bare_human_cmd, ws, expected_status=0)
    assert human.stderr == "", human.stderr
    assert "cxabi  semantic  strict  guarantee=native unsafe=categorized max_unsafe_blocks=2" in human.stdout, human.stdout
    assert "cxrt  semantic  strict  guarantee=native unsafe=categorized max_unsafe_blocks=11" in human.stdout, human.stdout
    assert "cxabi  initialization  off  none" in human.stdout, human.stdout
    checks.append({"binary": cx.name, "cmd": bare_human_cmd, "exitCode": 0, "format": "human"})

    # 4. Bare `cx safety` preserves policy enforcement (never silently bypasses).
    portable_json, _ = run_json(
        cx,
        ["safety", "--package", "cxabi", "--compiler", "cxc", "--portable", "--offline", "--json"],
        ws,
        expected_status=0,
    )
    assert portable_json["policies"]["cxabi"]["guarantee"] == "portable", portable_json
    assert portable_json["policies"]["cxrt"]["guarantee"] == "portable", portable_json

    verified_err, _ = run_json(
        cx,
        ["safety", "--package", "cxabi", "--compiler", "cxc", "--verified", "--offline", "--json"],
        ws,
        expected_status=1,
    )
    assert verified_err["format"] == "cx-error/1" and verified_err["error"]["code"] == "safety", verified_err
    assert "CX1104" in verified_err["error"]["message"], verified_err

    gcc_err, _ = run_json(
        cx,
        ["safety", "--package", "cxabi", "--compiler", "gcc", "--offline", "--json"],
        ws,
        expected_status=1,
    )
    assert gcc_err["format"] == "cx-error/1" and gcc_err["error"]["code"] == "safety", gcc_err

    baseline_arg_err, _ = run_json(
        cx,
        ["safety", "--package", "cxabi", "--baseline", "review.json", "--offline", "--json"],
        ws,
        expected_status=1,
    )
    assert baseline_arg_err["format"] == "cx-error/1", baseline_arg_err
    assert baseline_arg_err["error"]["code"] == "arguments", baseline_arg_err
    assert "use cx safety explain CODE, audit or report" in baseline_arg_err["error"]["message"], baseline_arg_err

    # 5. Bare `cx safety` on legacy project and with `--strict`.
    leg_json, _ = run_json(
        cx,
        ["safety", "--compiler", "cxc", "--offline", "--json"],
        legacy,
        expected_status=0,
    )
    assert leg_json["format"] == "cx-safety-policy/1", leg_json
    assert leg_json["modes"] == {"leg": "legacy"}, leg_json
    assert leg_json["semanticChecks"] is False, leg_json
    assert leg_json["policies"] == {}, leg_json
    conv = next(r for r in leg_json["rules"] if r["rule"] == "conversions")
    assert conv["request"] == "warn" and conv["supported"] is True and conv["evidence"] == "compiler warning", conv

    leg_human = run_raw(cx, ["safety", "--compiler", "cxc", "--offline"], legacy, expected_status=0)
    assert "leg  conversions  warn  compiler warning" in leg_human.stdout, leg_human.stdout
    assert "semantic" not in leg_human.stdout, leg_human.stdout

    leg_strict_json, _ = run_json(
        cx,
        ["safety", "--compiler", "cxc", "--strict", "--offline", "--json"],
        legacy,
        expected_status=0,
    )
    assert leg_strict_json["modes"] == {"leg": "strict"}, leg_strict_json
    assert leg_strict_json["semanticChecks"] is True, leg_strict_json
    assert leg_strict_json["policies"]["leg"]["mode"] == "strict", leg_strict_json

    # 6. Bare `cx safety` with a real policy blocker exits 1 without hiding blockers.
    blk_json, _ = run_json(
        cx,
        ["safety", "--compiler", "cxc", "--offline", "--json"],
        blocked,
        expected_status=1,
    )
    assert blk_json["format"] == "cx-safety-policy/1", blk_json
    assert blk_json["blockers"] and any("bounds (proof)" in b for b in blk_json["blockers"]), blk_json
    assert blk_json["policies"]["blocked"]["mode"] == "strict", blk_json
    bounds_row = next(r for r in blk_json["rules"] if r["rule"] == "bounds")
    assert bounds_row["supported"] is False and bounds_row["request"] == "proof", bounds_row

    blk_human = run_raw(cx, ["safety", "--compiler", "cxc", "--offline"], blocked, expected_status=1)
    assert "cx[safety]" in blk_human.stderr and "bounds (proof)" in blk_human.stderr, blk_human.stderr

    # 7. Explicit actions (`audit`, `report`, `explain`, invalid action) remain compatible.
    audit_json, _ = run_json(cx, audit_json_cmd, ws, expected_status=0)
    assert audit_json["format"] == "cx-safety-evidence/1", audit_json
    assert audit_json["ok"] is True and audit_json["complete"] is True, audit_json
    assert audit_json["unsafeBlocks"] == 1 and audit_json["translationUnits"] >= 2, audit_json

    audit_human = run_raw(cx, audit_human_cmd, ws, expected_status=0)
    assert "1 unsafe blocks" in audit_human.stdout, audit_human.stdout
    checks.append({"binary": cx.name, "cmd": audit_human_cmd, "exitCode": 0, "format": "human"})

    report_json, _ = run_json(cx, report_json_cmd, ws, expected_status=0)
    assert report_json["format"] == "cx-safety-evidence/1", report_json
    assert report_json["ok"] is True and report_json["complete"] is True, report_json
    assert report_json["unsafeBlocks"] == 1, report_json

    explain_json, _ = run_json(cx, ["safety", "explain", "CX2003", "--json"], tmp, expected_status=0)
    assert explain_json["format"] == "cx-safety-explanation/1", explain_json
    assert explain_json["category"] == "lifetime" and explain_json["code"] == "CX2003", explain_json

    explain_human = run_raw(cx, ["safety", "explain", "CX2003"], tmp, expected_status=0)
    assert "CX2003  lifetime" in explain_human.stdout, explain_human.stdout

    invalid_action, _ = run_json(cx, ["safety", "bogus", "--json"], tmp, expected_status=105)
    assert invalid_action["format"] == "cx-error/1" and invalid_action["error"]["code"] == "arguments", invalid_action

    # 8. Bounded CI caller check: `cx ci` keeps its existing `safety.rules` object shape.
    run_json(cx, ["lock", "--offline", "--json"], ci_pkg, expected_status=0)
    ci_out = tmp / "ci-evidence"
    ci_json, _ = run_json(
        cx,
        ["ci", "--build-only", "--offline", "--out", str(ci_out), "--json"],
        ci_pkg,
        expected_status=0,
    )
    assert ci_json["format"] == "cx-ci/1", ci_json
    assert ci_json["checked"]["semanticSafety"] is True, ci_json
    assert ci_json["safety"]["semanticChecks"] is True, ci_json["safety"]
    assert ci_json["safety"]["completeMemorySafetyProof"] is False, ci_json["safety"]
    assert ci_json["safety"]["modes"] == {"ci-pkg": "strict"}, ci_json["safety"]
    assert isinstance(ci_json["safety"]["rules"], dict), ci_json["safety"]
    assert ci_json["safety"]["rules"]["ci-pkg"] == {
        "mode": "strict",
        "guarantee": "native",
        "unsafe": "categorized",
        "deny_new_unsafe": False,
        "require_safety_comment": True,
        "deny_unreviewed_unsafe": False,
        "max_unsafe_blocks": 1,
    }, ci_json["safety"]
    saved_ci = json.loads((ci_out / "report.json").read_text(encoding="utf-8"))
    assert saved_ci["safety"] == ci_json["safety"], saved_ci["safety"]

    return {
        "format": "cx-safety-default-tests/1",
        "schema": 1,
        "baselineRedVerified": baseline_verified,
        "schemaValidated": bool(args.validate),
        "checks": len(checks),
        "cases": checks,
    }


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", type=Path, required=True)
    parser.add_argument("--cxc", type=Path)
    parser.add_argument("--baseline-cx", type=Path)
    parser.add_argument("--tmp", type=Path)
    parser.add_argument("--validate", action="store_true")
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    if args.tmp:
        args.tmp.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(
        dir=args.tmp.resolve() if args.tmp else None, prefix="cx-safety-default-"
    ) as td:
        report = exercise(args, Path(td))
    if args.json:
        args.json.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(
        f"{report['checks']} safety default checks passed "
        f"(baselineRedVerified={report['baselineRedVerified']}, schemaValidated={report['schemaValidated']})"
    )


if __name__ == "__main__":
    main()
