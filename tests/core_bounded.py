#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Maintainer verification runner for the ROADMAP 18.4 bounded-integer increment.

Exercises:
1. Standard C++23 runtime, constexpr, noexcept, exhaustive 8-bit, and wide-width
   arithmetic/indexing/slicing tests on available standard compilers (GCC, Clang,
   Clang trapping UBSan) and CXC.
2. Unchanged existing support/cx/safety.hpp behavior.
3. Compile-negative translation units for invalid template ranges, rejected factory
   types, mixed arithmetic types, mutability/immutability invariants, and const/lifetime
   borrowing rules.
4. A real user program built through CX/CXC under Strict (positive + negative checks),
   Legacy, and diagnosed Portable-mode limitations.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
WARNING_FLAGS = [
    "-std=c++23",
    "-Wall",
    "-Wextra",
    "-Wpedantic",
    "-Wshadow",
    "-Wconversion",
    "-Wsign-conversion",
    "-Werror",
]

COMPILE_NEGATIVE_CASES: list[tuple[str, str]] = [
    (
        "invalid_range_lo_gt_hi",
        "#include <cx/core/bounded.hpp>\nusing B = cx::Bounded<int, 10, 5>;\nint f() { return sizeof(B); }\n",
    ),
    (
        "invalid_range_unsigned_neg_bound",
        "#include <cx/core/bounded.hpp>\nusing B = cx::Bounded<unsigned, -1, 5>;\nint f() { return sizeof(B); }\n",
    ),
    (
        "invalid_range_narrowing_upper",
        "#include <cstdint>\n#include <cx/core/bounded.hpp>\nusing B = cx::Bounded<std::int8_t, 0, 200>;\nint f() { return sizeof(B); }\n",
    ),
    (
        "invalid_type_bool",
        "#include <cx/core/bounded.hpp>\nusing B = cx::Bounded<bool, false, true>;\nint f() { return sizeof(B); }\n",
    ),
    (
        "invalid_type_char",
        "#include <cx/core/bounded.hpp>\nusing B = cx::Bounded<char, 0, 10>;\nint f() { return sizeof(B); }\n",
    ),
    (
        "invalid_type_cv_const",
        "#include <cx/core/bounded.hpp>\nusing B = cx::Bounded<const int, 0, 10>;\nint f() { return sizeof(B); }\n",
    ),
    (
        "no_default_construct",
        "#include <cx/core/bounded.hpp>\nvoid f() { cx::Bounded<int, 0, 10> b; (void)b; }\n",
    ),
    (
        "no_direct_construct",
        "#include <cx/core/bounded.hpp>\nvoid f() { cx::Bounded<int, 0, 10> b(5); (void)b; }\n",
    ),
    (
        "no_implicit_conversion_to_int",
        "#include <cx/core/bounded.hpp>\nint f() { auto b = *cx::Bounded<int, 0, 10>::make(5); int x = b; return x; }\n",
    ),
    (
        "no_mutable_ref_value",
        "#include <cx/core/bounded.hpp>\nvoid f() { auto b = *cx::Bounded<int, 0, 10>::make(5); int &r = b.value(); r = 99; }\n",
    ),
    (
        "factory_rejects_bool",
        "#include <cx/core/bounded.hpp>\nauto f() { return cx::Bounded<int, 0, 10>::make(true); }\n",
    ),
    (
        "factory_rejects_char",
        "#include <cx/core/bounded.hpp>\nauto f() { return cx::Bounded<int, 0, 10>::make('a'); }\n",
    ),
    (
        "factory_rejects_double",
        "#include <cx/core/bounded.hpp>\nauto f() { return cx::Bounded<int, 0, 10>::make(1.5); }\n",
    ),
    (
        "factory_rejects_enum",
        "#include <cx/core/bounded.hpp>\nenum class E { a = 1 };\nauto f() { return cx::Bounded<int, 0, 10>::make(E::a); }\n",
    ),
    (
        "factory_rejects_implicit_conv",
        "#include <cx/core/bounded.hpp>\nstruct S { operator int() const { return 1; } };\nauto f() { return cx::Bounded<int, 0, 10>::make(S{}); }\n",
    ),
    (
        "try_cast_rejects_bool",
        "#include <cx/core/bounded.hpp>\nauto f() { return cx::try_cast<int>(true); }\n",
    ),
    (
        "mixed_try_add",
        "#include <cx/core/bounded.hpp>\nauto f() { return cx::try_add(1, 2u); }\n",
    ),
    (
        "mixed_try_add_explicit_t",
        "#include <cx/core/bounded.hpp>\nauto f() { return cx::try_add<int>(1, 2u); }\n",
    ),
    (
        "mixed_try_sub",
        "#include <cstdint>\n#include <cx/core/bounded.hpp>\nauto f() { return cx::try_sub(std::int8_t{1}, 1); }\n",
    ),
    (
        "mixed_try_mul",
        "#include <cx/core/bounded.hpp>\nauto f() { return cx::try_mul(1, 2LL); }\n",
    ),
    (
        "mixed_try_div",
        "#include <cx/core/bounded.hpp>\nauto f() { return cx::try_div(10u, 2); }\n",
    ),
    (
        "mixed_try_mod",
        "#include <cx/core/bounded.hpp>\nauto f() { return cx::try_mod(10, 2u); }\n",
    ),
    (
        "at_bound_equals_length",
        "#include <array>\n#include <cx/core/bounded.hpp>\nint f() { std::array<int, 99> a{}; auto i = *cx::Bounded<int, 0, 99>::make(0); return cx::at(a, i); }\n",
    ),
    (
        "at_negative_lower_bound",
        "#include <array>\n#include <cx/core/bounded.hpp>\nint f() { std::array<int, 10> a{}; auto i = *cx::Bounded<int, -1, 5>::make(0); return cx::at(a, i); }\n",
    ),
    (
        "at_rvalue_std_array",
        "#include <array>\n#include <cx/core/bounded.hpp>\nint f() { auto i = *cx::Bounded<int, 0, 3>::make(0); return cx::at(std::array<int, 4>{1, 2, 3, 4}, i); }\n",
    ),
    (
        "try_at_rvalue_vector",
        "#include <vector>\n#include <cx/core/bounded.hpp>\nauto f() { return cx::try_at(std::vector<int>{1, 2, 3}, 0); }\n",
    ),
    (
        "try_at_vector_bool_proxy",
        "#include <vector>\n#include <cx/core/bounded.hpp>\nauto f() { std::vector<bool> vb{true}; return cx::try_at(vb, 0); }\n",
    ),
    (
        "try_at_const_mutation",
        "#include <vector>\n#include <cx/core/bounded.hpp>\nvoid f(const std::vector<int> &v) { auto r = cx::try_at(v, 0); if (r) r->get() = 5; }\n",
    ),
    (
        "slice_rvalue_vector",
        "#include <vector>\n#include <cx/core/bounded.hpp>\nauto f() { return cx::slice(std::vector<int>{1, 2, 3}, 0, 1); }\n",
    ),
    (
        "slice_const_mutation",
        "#include <vector>\n#include <cx/core/bounded.hpp>\nvoid f(const std::vector<int> &v) { auto s = cx::slice(v, 0, 1); if (s) (*s)[0] = 5; }\n",
    ),
    (
        "explicit_make_u8_narrow",
        "#include <cstdint>\n#include <cx/core/bounded.hpp>\nauto f() { return cx::Bounded<std::uint8_t, 0, 10>::make<std::uint8_t>(257); }\n",
    ),
    (
        "explicit_make_float_override",
        "#include <cx/core/bounded.hpp>\nauto f() { return cx::Bounded<int, 0, 10>::make<int>(3.5); }\n",
    ),
    (
        "explicit_try_cast_input_override",
        "#include <cstdint>\n#include <cx/core/bounded.hpp>\nauto f() { return cx::try_cast<std::uint8_t, std::uint8_t>(257); }\n",
    ),
    (
        "explicit_try_add_u8_narrow",
        "#include <cstdint>\n#include <cx/core/bounded.hpp>\nauto f() { return cx::try_add<std::uint8_t>(256, std::uint8_t{1}); }\n",
    ),
    (
        "explicit_try_sub_u8_narrow",
        "#include <cstdint>\n#include <cx/core/bounded.hpp>\nauto f() { return cx::try_sub<std::uint8_t>(256, std::uint8_t{1}); }\n",
    ),
    (
        "explicit_try_mul_u8_narrow",
        "#include <cstdint>\n#include <cx/core/bounded.hpp>\nauto f() { return cx::try_mul<std::uint8_t>(256, std::uint8_t{1}); }\n",
    ),
    (
        "explicit_try_div_u8_narrow",
        "#include <cstdint>\n#include <cx/core/bounded.hpp>\nauto f() { return cx::try_div<std::uint8_t>(256, std::uint8_t{1}); }\n",
    ),
    (
        "explicit_try_mod_u8_narrow",
        "#include <cstdint>\n#include <cx/core/bounded.hpp>\nauto f() { return cx::try_mod<std::uint8_t>(256, std::uint8_t{1}); }\n",
    ),
    (
        "explicit_try_shl_u8_narrow",
        "#include <cstdint>\n#include <cx/core/bounded.hpp>\nauto f() { return cx::try_shl<std::uint8_t, std::uint8_t>(257, 256); }\n",
    ),
    (
        "explicit_try_at_index_override",
        "#include <cstdint>\n#include <vector>\n#include <cx/core/bounded.hpp>\nauto f(std::vector<int> &v) { return cx::try_at<std::vector<int> &, std::uint8_t>(v, 256); }\n",
    ),
    (
        "explicit_slice_index_override",
        "#include <cstdint>\n#include <vector>\n#include <cx/core/bounded.hpp>\nauto f(std::vector<int> &v) { return cx::slice<std::vector<int> &, std::uint8_t, std::uint8_t>(v, 256, 256); }\n",
    ),
    (
        "error_rejects_temporary_string",
        "#include <string>\n#include <cx/core/result.hpp>\nauto f() { return cx::Error::out_of_range(std::string(\"tmp\")); }\n",
    ),
    (
        "error_ctor_rejects_string_view",
        "#include <string_view>\n#include <cx/core/result.hpp>\nauto f() { return cx::Error(cx::ErrorCode::overflow, std::string_view(\"tmp\")); }\n",
    ),
]


def restricted_env(extra_bins: list[Path] | None = None, *, cx_work: Path | None = None) -> dict[str, str]:
    env: dict[str, str] = {}
    for key in ("SYSTEMROOT", "SystemRoot", "WINDIR", "TEMP", "TMP", "HOME", "USERPROFILE"):
        if key in os.environ:
            env[key] = os.environ[key]
    parts: list[str] = []
    if extra_bins:
        parts.extend(str(p) for p in extra_bins)
    if os.name == "nt":
        sysroot = os.environ.get("SystemRoot", r"C:\Windows")
        parts.append(str(Path(sysroot) / "System32"))
    else:
        parts.extend(["/usr/bin", "/bin"])
    env["PATH"] = os.pathsep.join(parts)
    env["NO_COLOR"] = "1"
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    if cx_work is not None:
        env["CX_SDK_STORE"] = str(cx_work / "sdk")
        env["CX_TARGET_STORE"] = str(cx_work / "targets")
    return env


def run(cmd: list[str], *, cwd: Path, env: dict[str, str], timeout: int = 180) -> subprocess.CompletedProcess[str]:
    return subprocess.run(cmd, cwd=cwd, env=env, capture_output=True, text=True, timeout=timeout)


def tool_version(exe: Path, env: dict[str, str]) -> str:
    p = run([str(exe), "--version"], cwd=ROOT, env=env, timeout=30)
    if p.returncode != 0:
        raise RuntimeError(f"failed to query version of {exe}: {p.stderr}")
    return p.stdout.splitlines()[0].strip() if p.stdout.strip() else ""


def compile_and_run_runtime(
    label: str,
    compiler: Path,
    env: dict[str, str],
    work: Path,
    *,
    extra_flags: list[str] | None = None,
) -> dict[str, object]:
    exe_suffix = ".exe" if os.name == "nt" else ""
    out_exe = work / f"core_bounded_{label}{exe_suffix}"
    flags = list(WARNING_FLAGS) + (extra_flags if extra_flags is not None else ["-O2"])
    cmd = [str(compiler), *flags, "-I", str(ROOT / "support"), str(ROOT / "tests/core_bounded_test.cpp"), "-o", str(out_exe)]
    build = run(cmd, cwd=ROOT, env=env)
    if build.returncode != 0:
        raise RuntimeError(f"[{label}] build failed:\n{build.stdout}\n{build.stderr}")
    exec_res = run([str(out_exe)], cwd=work, env=env)
    if exec_res.returncode != 0:
        raise RuntimeError(f"[{label}] runtime failed ({exec_res.returncode}):\n{exec_res.stdout}\n{exec_res.stderr}")
    match = re.search(r"PASS core_bounded_test checks=(\d+)", exec_res.stdout)
    if not match:
        raise RuntimeError(f"[{label}] unexpected stdout: {exec_res.stdout!r}")
    checks = int(match.group(1))
    print(f"PASS runtime [{label}]: {checks} checks", flush=True)
    return {"label": label, "compiler": str(compiler), "checks": checks, "flags": flags}


def compile_and_run_safety_compat(label: str, compiler: Path, env: dict[str, str], work: Path) -> dict[str, object]:
    exe_suffix = ".exe" if os.name == "nt" else ""
    out_exe = work / f"safety_support_{label}{exe_suffix}"
    cmd = [
        str(compiler),
        "-std=c++23",
        "-O2",
        "-I",
        str(ROOT / "support"),
        str(ROOT / "tests/safety_support.cpp"),
        "-o",
        str(out_exe),
    ]
    build = run(cmd, cwd=ROOT, env=env)
    if build.returncode != 0:
        raise RuntimeError(f"[{label}] safety_support.cpp build failed:\n{build.stdout}\n{build.stderr}")
    exec_res = run([str(out_exe)], cwd=work, env=env)
    if exec_res.returncode != 0:
        raise RuntimeError(f"[{label}] safety_support.cpp failed ({exec_res.returncode})")
    print(f"PASS safety_support compat [{label}]", flush=True)
    return {"label": label, "ok": True}


def compile_cli_types(label: str, compiler: Path, env: dict[str, str], work: Path) -> dict[str, object]:
    results = []
    for core_first in (False, True):
        command = [str(compiler), "-std=c++23", "-fsyntax-only", "-I", str(ROOT / "support"),
                   "-I", str(ROOT / "src"), "-isystem", str(ROOT / "third_party/include")]
        if core_first:
            command.append("-DCX_CORE_FIRST")
        command.append(str(ROOT / "tests/core_cli_types.cpp"))
        result = run(command, cwd=work, env=env, timeout=90)
        if result.returncode != 0:
            raise RuntimeError(f"[{label}] Core/CLI header order {core_first} failed: {result.stderr}")
        results.append({"coreFirst": core_first, "command": command,
                        "exitCode": result.returncode, "stdout": result.stdout, "stderr": result.stderr})
    print(f"PASS Core/CLI types [{label}]: both include orders", flush=True)
    return {"label": label, "orders": results}


def run_compile_negatives(label: str, compiler: Path, env: dict[str, str], work: Path) -> dict[str, object]:
    neg_dir = work / f"neg_{label}"
    neg_dir.mkdir(parents=True, exist_ok=True)
    passed = 0
    for name, source in COMPILE_NEGATIVE_CASES:
        src = neg_dir / f"{name}.cpp"
        src.write_text(source, encoding="utf-8", newline="\n")
        cmd = [str(compiler), "-std=c++23", "-fsyntax-only", "-I", str(ROOT / "support"), str(src)]
        res = run(cmd, cwd=neg_dir, env=env, timeout=60)
        if res.returncode == 0:
            raise RuntimeError(f"[{label}] compile-negative case '{name}' unexpectedly compiled!")
        passed += 1
    print(f"PASS compile-negative [{label}]: {passed}/{len(COMPILE_NEGATIVE_CASES)} rejected", flush=True)
    return {"label": label, "cases": passed}


def run_cx_integration(cx: Path, cxc: Path | None, work: Path, validate_schema: bool) -> dict[str, object]:
    env = restricted_env(cx_work=work)
    if cxc is not None:
        env["CX_CXC"] = str(cxc)

    validator = None
    if validate_schema:
        from jsonschema import Draft202012Validator

        schema = json.loads((ROOT / "schema/automation.schema.json").read_bytes())
        validator = Draft202012Validator(schema)

    def call_cx(cwd: Path, *args: str, expected_status: int = 0) -> dict[str, object]:
        p = run([str(cx), "--json", *args], cwd=cwd, env=env, timeout=240)
        if p.returncode != expected_status:
            raise RuntimeError(
                f"cx {' '.join(args)} returned {p.returncode}, expected {expected_status}\n"
                f"stdout:\n{p.stdout[-1200:]}\nstderr:\n{p.stderr[-800:]}"
            )
        obj = json.loads(p.stdout)
        if validator is not None:
            validator.validate(obj)
        return obj

    def stage_headers(app_dir: Path) -> None:
        inc = app_dir / "include/cx"
        (inc / "core").mkdir(parents=True, exist_ok=True)
        shutil.copyfile(ROOT / "support/cx/safety.hpp", inc / "safety.hpp")
        shutil.copyfile(ROOT / "support/cx/core/result.hpp", inc / "core/result.hpp")
        shutil.copyfile(ROOT / "support/cx/core/bounded.hpp", inc / "core/bounded.hpp")

    def write_manifest(app_dir: Path, name: str, mode: str) -> None:
        (app_dir / "cx.toml").write_text(
            f'[package]\nname = "{name}"\nversion = "0.1.0"\ncpp = 23\n\n'
            f'[safety]\nmode = "{mode}"\n\n'
            f'[native]\nkind = "app"\nsources = ["src/main.cpp"]\n\n'
            f'[native.common]\nincludes = ["include"]\n',
            encoding="utf-8",
            newline="\n",
        )

    app_dir = work / "cx-user-app"
    if app_dir.exists():
        shutil.rmtree(app_dir)
    (app_dir / "src").mkdir(parents=True, exist_ok=True)
    stage_headers(app_dir)
    write_manifest(app_dir, "bounded-app", "strict")
    shutil.copyfile(ROOT / "tests/core_bounded_app.cpp", app_dir / "src/main.cpp")

    # 1. Strict positive run, safety report, and release build.
    strict_run = call_cx(app_dir, "run", expected_status=0)
    if "bounded-app ok 153 8" not in str(strict_run.get("stdout", "")):
        raise RuntimeError(f"unexpected bounded-app stdout: {strict_run.get('stdout')!r}")
    strict_report = call_cx(app_dir, "inspect", "safety", "report", expected_status=0)
    if not (
        strict_report.get("ok")
        and strict_report.get("complete")
        and strict_report.get("unsafeBlocks") == 0
        and strict_report.get("unsafeFunctions") == 0
        and strict_report.get("diagnostics") == []
    ):
        raise RuntimeError(f"unexpected strict safety report: {strict_report}")
    call_cx(app_dir, "build", "--release", expected_status=0)
    print("PASS cx strict positive (run, safety report, release build)", flush=True)

    # 2. Diagnosed portable-mode limitation on cx::try_* in user-included header.
    portable_try = call_cx(app_dir, "check", "--portable", expected_status=1)
    portable_try_codes = sorted({d.get("code") for d in portable_try.get("diagnostics", []) if d.get("code")})
    if not {"CX3005", "CX3007", "CX3008"}.issubset(portable_try_codes):
        raise RuntimeError(f"expected CX3005/CX3007/CX3008 in portable check, got {portable_try_codes}")
    print(f"PASS cx portable diagnosis (try_*): recorded {portable_try_codes}", flush=True)

    # 3. Diagnosed portable-mode limitation on cx::at (Bounded invariant not propagated by CXC 0.1.0).
    port_at_dir = work / "cx-portable-at"
    if port_at_dir.exists():
        shutil.rmtree(port_at_dir)
    (port_at_dir / "src").mkdir(parents=True, exist_ok=True)
    stage_headers(port_at_dir)
    write_manifest(port_at_dir, "bounded-port-at", "strict")
    (port_at_dir / "src/main.cpp").write_text(
        "#include <array>\n#include <vector>\n#include <cx/core/bounded.hpp>\n"
        "int main() {\n"
        "    const std::array<int, 4> table{10, 20, 30, 40};\n"
        "    auto i = cx::Bounded<int, 0, 3>::make(2);\n"
        "    if (!i) return 1;\n"
        "    int v = cx::at(table, *i);\n"
        "    std::vector<int> dyn{7, 8, 9};\n"
        "    int c = 0;\n"
        "    { auto cell = cx::try_at(dyn, *i); if (!cell) return 2; c = cell->get(); }\n"
        "    auto part = cx::slice(dyn, 1, 2);\n"
        "    return (part && v == 30 && c == 9 && part->size() == 2) ? 0 : 3;\n"
        "}\n",
        encoding="utf-8",
        newline="\n",
    )
    portable_at = call_cx(port_at_dir, "check", "--portable", expected_status=1)
    portable_at_codes = sorted({d.get("code") for d in portable_at.get("diagnostics", []) if d.get("code")})
    if portable_at_codes != ["CX3003"]:
        raise RuntimeError(f"expected ['CX3003'] on portable cx::at check, got {portable_at_codes}")
    print(f"PASS cx portable diagnosis (at): recorded {portable_at_codes}", flush=True)

    # 4. Strict negative checks (confirming real Strict enforcement alongside bounded APIs).
    neg_dir = work / "cx-strict-neg"
    if neg_dir.exists():
        shutil.rmtree(neg_dir)
    (neg_dir / "src").mkdir(parents=True, exist_ok=True)
    stage_headers(neg_dir)
    write_manifest(neg_dir, "bounded-neg", "strict")

    strict_neg_cases = [
        (
            "try_at_invalidated_by_push_back",
            "CX2003",
            "#include <vector>\n#include <cx/core/bounded.hpp>\n"
            "int main() {\n"
            "    std::vector<int> v{1, 2, 3};\n"
            "    auto cell = cx::try_at(v, 0);\n"
            "    v.push_back(4);\n"
            "    return cell ? cell->get() : 0;\n"
            "}\n",
        ),
        (
            "slice_escapes_local_vector",
            "CX2004",
            "#include <vector>\n#include <cx/core/bounded.hpp>\n"
            "cx::Result<std::span<int>> escape_slice() {\n"
            "    std::vector<int> local{1, 2, 3};\n"
            "    return cx::slice(local, 0, 2);\n"
            "}\n"
            "int main() { return escape_slice() ? 0 : 1; }\n",
        ),
        (
            "raw_pointer_deref_still_blocked",
            "CX1003",
            "#include <cx/core/bounded.hpp>\n"
            "int load(int *p) { return *p; }\n"
            "int main() { auto b = cx::Bounded<int, 0, 5>::make(1); int x = b ? b->value() : 0; return load(&x); }\n",
        ),
    ]
    neg_results = []
    for name, expected_code, code_text in strict_neg_cases:
        (neg_dir / "src/main.cpp").write_text(code_text, encoding="utf-8", newline="\n")
        resp = call_cx(neg_dir, "check", expected_status=1)
        codes = sorted({d.get("code") for d in resp.get("diagnostics", []) if d.get("code")})
        if expected_code not in codes:
            raise RuntimeError(f"strict negative '{name}' expected {expected_code}, got {codes}")
        neg_results.append({"case": name, "expected": expected_code, "codes": codes})
        print(f"PASS cx strict negative [{name}]: {expected_code}", flush=True)

    # 5. Legacy mode comparison build and run.
    write_manifest(app_dir, "bounded-app", "legacy")
    legacy_run = call_cx(app_dir, "run", expected_status=0)
    if "bounded-app ok 153 8" not in str(legacy_run.get("stdout", "")):
        raise RuntimeError(f"unexpected legacy bounded-app stdout: {legacy_run.get('stdout')!r}")
    print("PASS cx legacy run", flush=True)

    return {
        "cx": str(cx),
        "compiler": strict_report.get("compiler"),
        "strictPositive": {
            "stdout": str(strict_run.get("stdout", "")).strip(),
            "functions": strict_report.get("functions"),
            "unsafeBlocks": strict_report.get("unsafeBlocks"),
            "unsafeFunctions": strict_report.get("unsafeFunctions"),
            "complete": strict_report.get("complete"),
        },
        "strictNegatives": neg_results,
        "portableDiagnoses": {
            "tryOps": portable_try_codes,
            "staticAt": portable_at_codes,
        },
        "legacyOk": True,
    }


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", type=Path, help="Path to cx executable")
    parser.add_argument("--cxc", type=Path, help="Path to cxc executable (optional override)")
    parser.add_argument("--gcc", type=Path, help="Path to g++ executable")
    parser.add_argument("--clang", type=Path, help="Path to clang++ executable")
    parser.add_argument("--work", type=Path, help="Working directory for generated build artifacts")
    parser.add_argument("--schema", action="store_true", help="Validate CX JSON outputs against automation schema")
    parser.add_argument("--json-out", type=Path, help="Write structured summary JSON to this path")
    args = parser.parse_args()

    temp_ctx = None
    if args.work is not None:
        work = args.work.resolve()
        work.mkdir(parents=True, exist_ok=True)
    else:
        temp_ctx = tempfile.TemporaryDirectory(prefix="cx-core-bounded-")
        work = Path(temp_ctx.name).resolve()

    try:
        summary: dict[str, object] = {
            "format": "cx-core-bounded-test/1",
            "toolchains": {},
            "runtime": [],
            "safetyCompat": [],
            "cliTypesCompat": [],
            "compileNegative": [],
            "cxIntegration": None,
        }

        gcc = args.gcc.resolve(strict=True) if args.gcc else (Path(p) if (p := shutil.which("g++")) else None)
        clang = args.clang.resolve(strict=True) if args.clang else (Path(p) if (p := shutil.which("clang++")) else None)
        cx = args.cx.resolve(strict=True) if args.cx else None
        cxc = args.cxc.resolve(strict=True) if args.cxc else None
        if cxc is None and cx is not None:
            candidate = cx.parent.parent / ("lib/cxc/bin/cxc.exe" if os.name == "nt" else "lib/cxc/bin/cxc")
            if candidate.is_file():
                cxc = candidate

        if gcc is None and clang is None and cxc is None and cx is None:
            raise RuntimeError("no compiler (--gcc, --clang, --cxc, or --cx) was provided or found on PATH")

        if gcc is not None:
            gcc_env = restricted_env([gcc.parent])
            summary["toolchains"]["gcc"] = {"path": str(gcc), "version": tool_version(gcc, gcc_env)}
            summary["runtime"].append(compile_and_run_runtime("gcc", gcc, gcc_env, work))
            summary["safetyCompat"].append(compile_and_run_safety_compat("gcc", gcc, gcc_env, work))
            summary["cliTypesCompat"].append(compile_cli_types("gcc", gcc, gcc_env, work))
            summary["compileNegative"].append(run_compile_negatives("gcc", gcc, gcc_env, work))

        if clang is not None:
            clang_env = restricted_env([clang.parent])
            summary["toolchains"]["clang"] = {"path": str(clang), "version": tool_version(clang, clang_env)}
            summary["runtime"].append(compile_and_run_runtime("clang", clang, clang_env, work))
            summary["cliTypesCompat"].append(compile_cli_types("clang", clang, clang_env, work))
            summary["runtime"].append(
                compile_and_run_runtime(
                    "clang_ubsan_trap",
                    clang,
                    clang_env,
                    work,
                    extra_flags=["-O1", "-fsanitize=undefined", "-fsanitize-trap=undefined"],
                )
            )
            summary["compileNegative"].append(run_compile_negatives("clang", clang, clang_env, work))

        if cxc is not None:
            cxc_env = restricted_env()
            summary["toolchains"]["cxc"] = {"path": str(cxc), "version": tool_version(cxc, cxc_env)}
            summary["runtime"].append(compile_and_run_runtime("cxc", cxc, cxc_env, work))
            summary["safetyCompat"].append(compile_and_run_safety_compat("cxc", cxc, cxc_env, work))
            summary["cliTypesCompat"].append(compile_cli_types("cxc", cxc, cxc_env, work))
            summary["compileNegative"].append(run_compile_negatives("cxc", cxc, cxc_env, work))

        if cx is not None:
            cx_env = restricted_env(cx_work=work)
            summary["toolchains"]["cx"] = {"path": str(cx), "version": tool_version(cx, cx_env)}
            summary["cxIntegration"] = run_cx_integration(cx, cxc, work, args.schema)

        if args.json_out is not None:
            args.json_out.parent.mkdir(parents=True, exist_ok=True)
            args.json_out.write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8", newline="\n")

        total_neg = sum(item["cases"] for item in summary["compileNegative"])
        total_runtime_checks = sum(item["checks"] for item in summary["runtime"])
        print(
            f"ALL PASS: {len(summary['runtime'])} runtime suites ({total_runtime_checks} checks), "
            f"{len(summary['safetyCompat'])} safety.hpp compat suites, "
            f"{total_neg} compile-negative checks"
            + (", CX Strict/Portable/Legacy integration verified" if summary["cxIntegration"] else ""),
            flush=True,
        )
        return 0
    finally:
        if temp_ctx is not None:
            temp_ctx.cleanup()


if __name__ == "__main__":
    raise SystemExit(main())
