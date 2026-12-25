#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Build cxrt/cxabi in Strict, run their original C/C++ clients, and test the gates.

The library translation units are Strict. The existing host_runtime.cpp and
host_abi.c remain ordinary C++ and ISO C consumers of the same binary ABI.
All mutations affect private temporary sources, never the supplied SDK/source.
"""
import argparse
from collections import Counter
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile
import time


ROOT = Path(__file__).resolve().parents[1]
WIN = os.name == "nt"
EXE = ".exe" if WIN else ""
PROFILE = ["-std=c++29", "-fmodules", "-freflection", "-fcontracts",
           "-fcontract-evaluation-semantic=enforce", "-fpattern-matching"]
STRICT = ["--strict", "-fcx-unsafe-categories"]
SOURCES = ["packages/cxrt/cx.toml", "packages/cxabi/cx.toml",
           "src/runtime/cxrt.cpp", "src/runtime/cxrt.hpp",
           "src/runtime/cxabi.cpp", "src/runtime/cxabi.h",
           "tests/host_runtime.cpp", "tests/host_abi.c", "src/parallel.hpp",
           "tests/runtime_strict.py", "support/cx/safety.hpp",
           "support/cx/core/bounded.hpp", "support/cx/core/result.hpp"]


def sha(file):
    return hashlib.sha256(Path(file).read_bytes()).hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", type=Path, required=True)
    parser.add_argument("--cxc-root", type=Path, required=True)
    parser.add_argument("--work", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    args.work.mkdir(parents=True, exist_ok=True)
    args.out.parent.mkdir(parents=True, exist_ok=True)
    sdk = args.cxc_root.resolve(strict=True)
    cx = args.cx.resolve(strict=True)
    cxc = (sdk / "bin" / ("cxc" + EXE)).resolve(strict=True)
    gcc = (sdk / "bin" / ("gcc" + EXE)).resolve(strict=True)
    manifest = sdk / "share/cxc/sdk.json"
    # CXC inventories its C++ engine. Pin the real C frontend separately too:
    # the unchanged ISO C ABI client must actually pass through a C parser.
    frontends = [file.resolve(strict=True) for name in ("cc1plus" + EXE, "cc1" + EXE)
                 for file in (sdk / "libexec/gcc").glob("*/*/" + name)]
    if len(frontends) != 2:
        raise RuntimeError("expected one actual C and one C++ compiler frontend")
    tools = [cx, cxc, gcc, manifest, *frontends]
    pinned = {str(file): sha(file) for file in tools}
    before = {name: sha(ROOT / name) for name in SOURCES}
    env = {k: v for k, v in os.environ.items() if not k.startswith("CX_") and k not in
           ("CPATH", "CPLUS_INCLUDE_PATH", "C_INCLUDE_PATH", "LIBRARY_PATH",
            "COMPILER_PATH", "GCC_EXEC_PREFIX", "LD_PRELOAD")}
    env.update(CX_CXC=str(cxc), SOURCE_DATE_EPOCH="1797120000", TZ="UTC",
               LC_ALL="C", LANG="C", NO_COLOR="1")
    # The CXC wrapper sets its own loader environment; raw GNU gcc does not.
    # Its C frontend must see DLLs from this same selected SDK on Windows.
    env["PATH"] = str(sdk / "bin") + os.pathsep + env.get("PATH", "")
    records = []
    checks = 0
    report = {"format": "cx-runtime-strict-tests/1", "platform": os.name,
              "sourceRoot": str(ROOT), "cxcRoot": str(sdk), "profile": PROFILE,
              "libraryStrict": True, "ordinaryExistingClients": True,
              "completeMemorySafetyProof": False, "toolInputs": pinned,
              "sourceInputs": before, "commands": records,
              "explicitEnvironment": {"CX_CXC": str(cxc), "SOURCE_DATE_EPOCH": "1797120000",
                                      "TZ": "UTC", "LC_ALL": "C", "LANG": "C",
                                      "pathPrepend": str(sdk / "bin")}}

    def require(ok, message):
        nonlocal checks
        checks += 1
        if not ok:
            raise RuntimeError(message)

    def call(label, argv, cwd=ROOT, code=0, diagnostic=None, json_output=False):
        start = time.monotonic()
        p = subprocess.run([str(a) for a in argv], cwd=cwd, env=env,
                           text=True, errors="replace", capture_output=True, timeout=240)
        row = {"label": label, "argv": [str(a) for a in argv], "cwd": str(cwd),
               "exitCode": p.returncode, "stdout": p.stdout, "stderr": p.stderr,
               "seconds": time.monotonic() - start}
        records.append(row)
        if code is None:
            require(p.returncode != 0, label + " unexpectedly accepted")
        else:
            require(p.returncode == code, label + ": " + p.stderr[-4000:] + p.stdout[-4000:])
        if diagnostic:
            require(diagnostic in p.stderr + p.stdout,
                    label + " lacked " + diagnostic + ": " + p.stderr[-4000:])
        if json_output:
            row["data"] = json.loads(p.stdout)
            return row["data"]
        return p

    try:
        with tempfile.TemporaryDirectory(prefix="cxrt strict ", dir=args.work) as temp:
            temp = Path(temp).resolve()
            build = call("build-two-strict-packages", [cx, "build", "--package", "cxabi",
                         "--compiler", "cxc", "--release", "--offline", "--rebuild", "--json",
                         "-j2"], json_output=True)
            require(build["compiled"] == 2 and build["cached"] == 0,
                    "expected precisely the two actual package translation units")
            require(set(build["targets"]) == {"cxrt", "cxabi"}, "unexpected package closure")
            require(len(build["units"]) == 2, "unexpected unit count")
            for unit in build["units"]:
                require(all(flag in unit["arguments"] for flag in
                            [*PROFILE, "-fcx-safety=strict", "-fcx-unsafe-categories"]),
                        "actual library compiler invocation lost the required profile")
                require(sha(Path(unit["source"])) == unit["sourceSha256"], "stale source evidence")
                require(Path(unit["object"]).is_file(), "actual library object missing")
            archives = [Path(build["outputs"][name]) for name in ("cxabi", "cxrt")]
            report["libraryOutputs"] = {str(p): sha(p) for p in archives}
            audit = call("compiler-safety-audit", [cx, "inspect", "safety", "audit", "--package", "cxabi",
                         "--compiler", "cxc", "--release", "--offline", "--json", "-j2"],
                         json_output=True)
            require(audit["ok"] and audit["complete"] and audit["translationUnits"] == 2,
                    "compiler audit is not complete")
            require(audit["modes"] == {"cxabi": "strict", "cxrt": "strict"}, "mode relabelled")
            require(audit["unsafeFunctions"] == 0, "function-wide unsafe exemption")
            expected = Counter(cxrt=5 if WIN else 11, cxabi=2)
            require(Counter(r["package"] for r in audit["regions"]) == expected,
                    "unsafe boundary inventory changed")
            require(all(r["kind"] == "block" and r["comment"].strip()
                        for r in audit["regions"]), "unaudited or broad unsafe region")
            require(not audit["completeMemorySafetyProof"], "do not claim full safety proof")

            c_object = temp / "host_abi.o"
            call("original-ISO-C17-client", [gcc, "-std=c17", "-pedantic-errors", "-Wall",
                 "-Wextra", "-I", ROOT / "src", "-c", ROOT / "tests/host_abi.c", "-o", c_object])
            program = temp / ("host_runtime" + EXE)
            link = [cxc, *PROFILE, "-static", "-pthread", "-I", ROOT / "src",
                    ROOT / "tests/host_runtime.cpp", c_object, *archives, "-o", program]
            call("original-CXX29-client-link", link)
            run = call("original-host-runtime", [program])
            require(run.stdout.strip() == "C and C++ host runtime passed", "original runtime did not run")

            positive = temp / "strict_client.cpp"
            positive.write_text('''#include "runtime/cxrt.hpp"
#include "runtime/cxabi.h"
#include <stdexcept>
#include <type_traits>
static_assert(std::is_same_v<decltype(&cxabi_parallel_v1),
              int (*)(uint64_t, int32_t, cxabi_action_v1, void *, uint64_t *) noexcept>);
static int action(void *, uint64_t) { return 0; }
int main() {
    if (cxrt::dispatch(5, 2, action, nullptr) != 5) return 1;
    if (cxrt::dispatch(0, 0, nullptr, nullptr) != 0) return 2;
    bool rejected = false;
    try { cxrt::dispatch(1, 2, nullptr, nullptr); }
    catch (const std::invalid_argument &) { rejected = true; }
    if (!rejected) return 3;
    uint64_t failed = 0;
    int status = -1;
    // SAFETY: callback has no borrowed state; failed is live synchronous output.
    [[cx::unsafe("ffi")]] {
        status = cxabi_parallel_v1(9, 3, action, nullptr, &failed);
    }
    return status == CXABI_OK && failed == 9 ? 0 : 4;
}
''')
            positive_program = temp / ("strict_client" + EXE)
            call("strict-CXX-and-C-ABI-client", [cxc, *PROFILE, *STRICT, "-static", "-pthread", "-I",
                 ROOT / "src", positive, *archives, "-o", positive_program])
            call("strict-client-runtime", [positive_program])

            diagnostic_for = {"ffi": "CX1011", "variadic": "CX1009", "global": "CX1016",
                              "indirect_call": "CX1014", "pointer_deref": "CX1003"}
            # Use the actual compiler's physical region locations to remove one
            # grant at a time, then require a compiler error for that operation.
            for i, region in enumerate(audit["regions"]):
                source = ROOT / region["start"]["file"]
                lines = source.read_text().splitlines(keepends=True)
                line = region["start"]["line"] - 1
                grant = '[[cx::unsafe("' + region["category"] + '")]]'
                require(lines[line].count(grant) == 1, "ambiguous reported grant location")
                lines[line] = lines[line].replace(grant, "", 1)
                mutation = temp / ("removed_" + str(i) + ".cpp")
                mutation.write_text("".join(lines))
                call("remove-grant-" + str(i) + "-" + region["category"],
                     [cxc, *PROFILE, *STRICT, "-I", ROOT / "src/runtime", "-fsyntax-only", mutation],
                     code=None, diagnostic=diagnostic_for[region["category"]])

            negatives = {
                "raw-pointer": ("int f(int *p){ return *p; }", "CX1003"),
                "wrong-category": ('int f(int *p){ [[cx::unsafe("ffi")]] { return *p; } }', "CX1003"),
                "anonymous-unsafe": ('int f(int *p){ [[cx::unsafe]] { return *p; } }', "CX1102"),
                "known-uninitialized": ('int f(){ int n; [[cx::unsafe("ffi")]] { return n; } }', "CX2007"),
                "C-ABI-call": ('#include "runtime/cxabi.h"\nint f(){return cxabi_jobs_v1(1,1);}', "CX1011"),
            }
            for name, (text, diagnostic) in negatives.items():
                source = temp / (name + ".cpp")
                source.write_text(text + "\n")
                call(name, [cxc, *PROFILE, *STRICT, "-I", ROOT / "src", "-fsyntax-only", source],
                     code=None, diagnostic=diagnostic)

            # Check that the package policies, as well as the compiler, are real
            # gates. These are separate tiny projects; the library is not edited.
            policy = temp / "policy"
            policy.mkdir()
            manifest_text = '''[package]
name = "policy"
version = "0.1.0"
cpp = 29
[safety]
mode = "strict"
unsafe = "categorized"
[safety.audit]
require_safety_comment = true
max_unsafe_blocks = {budget}
[native]
kind = "app"
sources = ["main.cpp"]
'''
            for name, comment, budget, diagnostic in (
                    ("missing-SAFETY", "", 1, "CX1106"),
                    ("block-budget", "// SAFETY: caller provides live writable storage.\n", 0, "CX1105")):
                (policy / "cx.toml").write_text(manifest_text.format(budget=budget))
                (policy / "main.cpp").write_text('void f(int *p) {\n' + comment +
                    '[[cx::unsafe("pointer_deref")]] { *p = 1; }\n}\nint main(){return 0;}\n')
                result = call(name, [cx, "inspect", "safety", "audit", "--compiler", "cxc", "--offline", "--json"],
                              cwd=policy, code=None, diagnostic=diagnostic, json_output=True)
                require(not result["ok"], "audit policy was not enforced")

            report["auditSummary"] = {key: audit[key] for key in
                                      ("functions", "translationUnits", "unsafeBlocks", "unsafeFunctions")}
            report["grantRemovalCases"] = len(audit["regions"])
            report["platformBoundary"] = "Windows APIs" if WIN else "Linux POSIX and cgroup APIs"
        require(before == {name: sha(ROOT / name) for name in SOURCES}, "source input changed")
        require(pinned == {str(file): sha(file) for file in tools}, "tool or SDK changed")
        report["ok"] = True
    except Exception as error:
        report["ok"] = False
        report["failure"] = str(error)
        raise
    finally:
        report["checks"] = checks
        report["commandCount"] = len(records)
        args.out.write_text(json.dumps(report, indent=2) + "\n")
        print(json.dumps({"ok": report.get("ok"), "checks": checks,
                          "commands": len(records), "report": str(args.out)}))


if __name__ == "__main__":
    main()
