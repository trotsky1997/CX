#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Offline cx.cpp2/1 checks, mixed C++ linking and optional independent comparisons."""
import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import tempfile
from pathlib import Path


FIXTURES = Path(__file__).resolve().parent / "cppfront_fixtures"
WINDOWS = os.name == "nt"
REJECTIONS = {
    "out_read": "CX2007", "local_read": "CX2007", "out_partial": "CX2007",
    "alias_out": "CX2001", "alias_inout": "CX2001",
    "transfer_read": "CX2002", "conditional_read": "CX2002",
}


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def require(condition, *detail):
    if not condition:
        raise AssertionError(detail)


def test(args, workspace):
    sdk = args.root.resolve(strict=True)
    compiler = (sdk / "bin" / ("cxc.exe" if WINDOWS else "cxc")).resolve(strict=True)
    require(not args.cxc or args.cxc.samefile(compiler), "--cxc must belong to --root")
    args.cxc = compiler
    project = workspace / "mixed project"
    shutil.copytree(FIXTURES / "interop", project)
    env = {k: v for k, v in os.environ.items()
           if not k.startswith("CX_CPPFRONT") and k != "CPPFRONT_INCLUDE"}
    env["CX_CXC"] = str(compiler)
    report = {"format": "cx-cppfront-interop/1", "commands": 0, "cases": {}}

    def invoke(command, cwd=project, expected=True):
        command = list(map(str, command))
        result = subprocess.run(command, cwd=cwd, env=env, capture_output=True, timeout=300)
        if expected is not None:
            require((result.returncode == 0) == expected, command, result.returncode,
                    result.stdout[:1800], result.stderr[-2500:])
        report["commands"] += 1
        return result

    def cx(*command, error=None, cwd=project):
        request = [args.cx, *command, "--json"]
        if command[0] in ("check", "build", "test", "run"):
            request.append("-j1")
        proc = invoke(request, cwd, expected=error is None)
        try:
            data = json.loads(proc.stdout)
        except ValueError as exc:
            raise AssertionError((request, proc.stdout[:1200], proc.stderr[-1800:])) from exc
        if error:
            require(data["ok"] is False and data["error"]["code"] == error, command, data)
        return data

    tool = cx("tool", "cppfront", "info")
    require(tool["language"] == "cx.cpp2/1" and tool["dialect"] == "cx"
            and tool["minimumSafety"] == "strict", tool)
    report.update(host=tool["host"], version=tool["version"], frontend=tool["sha256"],
                  language=tool["language"])
    if args.oracle_root:
        oracle = args.oracle_root / "bin" / ("cppfront.exe" if WINDOWS else "cppfront")
        require(sha(oracle) != sha(Path(tool["path"])), "oracle must be independent")
        require(invoke([oracle, "-cx-version"], expected=None).stdout.strip() != b"cx.cpp2/1",
                "need the unmodified upstream translator")
        report["oracle"] = sha(oracle)
    require(cx("check")["ok"], "check")
    built = cx("build", "--offline", "--locked")
    units = {item["label"]: item for item in built["units"]}
    names = {"src/main.cpp", "src/peer.cpp", "src/peer.cpp2", "src/provider.cpp2"}
    require(set(units) == names, list(units))
    objects = {}
    for label, item in units.items():
        require("-fcx-safety=strict" in item["arguments"], label)
        objects[label] = Path(item["directory"]) / item["object"]
        require(objects[label].is_file(), label, objects[label])
        if label.endswith(".cpp2"):
            frontend = item["frontend"]
            require(frontend["sha256"] == tool["sha256"] and not frontend["lineDirectives"], label)
            require(sha(Path(item["generatedSource"])) == item["generatedSha256"], label)
            require(len(frontend["inputs"]) == 2 and frontend["mode"] == "mixed", label)
            require("-cx-map" in frontend["flags"] and frontend["sourceMapFormat"] == "cx.cpp2.lines/1", label)
            for entry in frontend["inputs"]:
                mapping = Path(entry["sourceMap"])
                require(sha(mapping) == entry["sourceMapSha256"], label, mapping)
                source = Path(entry["source"])
                if not source.is_absolute():
                    source = project / source
                source_count = len(source.read_bytes().splitlines())
                output_count = len(Path(entry["generated"]).read_bytes().splitlines())
                previous = 0
                for line in mapping.read_bytes().splitlines():
                    target, origin = map(int, line.split(b"\t"))
                    require(previous < target <= output_count and 0 < origin <= source_count, label, line)
                    previous = target
                require(previous, label, "empty source map")
        else:
            require("frontend" not in item, label)
    require(len(set(objects.values())) == 4, "object names must not collide")
    require(cx("build")["cached"] == 4, "warm build")
    require(cx("run")["stdout"].strip() == "interop 42", "C++ application")
    require(cx("test")["passed"] == 1, "Cpp2 test caller")
    report["strictUnits"] = len(units)
    provider = Path(units["src/provider.cpp2"]["generatedSource"])
    generated = provider.read_text(encoding="utf-8")
    for fragment in ("cpp2::impl::in<int>", "cpp2::impl::in<std::string>", "cpp2::impl::out<int>",
                     "int const&", "int&&", "bool&", "cpp2::impl::deferred_init<Tracked>"):
        require(fragment in generated, "unexpected cx.cpp2/1 translation", fragment)

    def symbols(path):
        raw = invoke([args.nm, "--format=posix", path]).stdout.decode("utf-8", "replace")
        return {name: kind for line in raw.splitlines() if len(line.split()) >= 2
                for name, kind, *_ in [line.split()] if name.startswith("_ZN6bridge")}

    if args.nm:
        cpp_peer = symbols(objects["src/peer.cpp"])
        cpp2_peer = symbols(objects["src/provider.cpp2"])
        both = {"_ZN6bridge6adjustEiRiRb", "_ZN6bridge8read_refERKi",
                "_ZN6bridge7by_copyEi", "_ZN6bridge7consumeEOi"}
        for name in both:
            require(cpp_peer.get(name) == "U" and cpp2_peer.get(name) == "T", name, cpp_peer, cpp2_peer)
        for name in ("_ZN6bridge10cpp_adjustEiRiRb", "_ZN6bridge9cpp_raiseEi",
                     "_ZN6bridge9cpp_probeERi", "_ZN6bridge9cpp_probeEOi"):
            require(cpp_peer.get(name) == "T" and cpp2_peer.get(name) == "U", name, cpp_peer, cpp2_peer)
        report["checkedImports"] = 8

    if args.oracle_root:
        # Independent upstream run. Never ask CXC to accept Cpp2. Keep the
        # generated peer.cpp away from the unrelated source of the same name.
        baseline = workspace / "upstream"
        baseline.mkdir()
        for name in ("provider.cpp2", "peer.cpp2", "shared.h2", "api.hpp", "main.cpp"):
            shutil.copyfile(project / "src" / name, baseline / name)
        shutil.copyfile(project / "src/peer.cpp", baseline / "ordinary.cpp")
        invoke([oracle, "-quiet", "-format-colon-errors", "-clean-cpp1",
                "shared.h2", "provider.cpp2", "peer.cpp2"], baseline)
        # Keep CXC, Strict, the language standard and CX runtime headers fixed.
        # This isolates translation differences and avoids mixing header versions.
        flags = [args.cxc, "-std=c++23", "-O0", "-g0", "-fcx-safety=strict",
                 "-isystem", extension / "include"]
        for stem in ("provider", "peer", "ordinary", "main"):
            invoke([*flags, "-c", stem + ".cpp", "-o", stem + ".o"], baseline)
        if args.nm:
            for name, label in (("provider", "src/provider.cpp2"), ("peer", "src/peer.cpp2"),
                                ("ordinary", "src/peer.cpp")):
                reference = symbols(baseline / (name + ".o"))
                integrated = symbols(objects[label])
                require(reference == integrated, label, reference, integrated)
            report["identicalSymbolTables"] = 3

        def link_and_run(tag, inputs):
            exe = baseline / (tag + (".exe" if WINDOWS else ""))
            invoke([args.cxc, *inputs, "-o", exe], baseline)
            require(invoke([exe], baseline).stdout.strip() == b"interop 42", tag)

        link_and_run("reference", ["main.o", "ordinary.o", "peer.o", "provider.o"])
        groups = [
            ("integrated", ["main.o", "ordinary.o"], [objects["src/peer.cpp2"], objects["src/provider.cpp2"]]),
            ("independent", [objects["src/main.cpp"], objects["src/peer.cpp"]], ["peer.o", "provider.o"]),
        ]
        for tag, plain_objects, cpp2_objects in groups:
            if args.ar:
                archive = "lib" + tag + ".a"
                invoke([args.ar, "rcs", archive, *cpp2_objects], baseline)
                cpp2_objects = [archive]
            link_and_run(tag, plain_objects + cpp2_objects)
        report["relinkedPrograms"] = 3
        report["staticLibraries"] = 2 if args.ar else 0

    # A normal C++ return type is absent from most Itanium symbol names.
    # Both languages see the same declarations, so the compiler can reject
    # a disagreement before the linker could silently accept it.
    api = project / "src/api.hpp"
    original = api.read_bytes()
    for before, after in ((b"int by_copy(int", b"bool by_copy(int"),
                          (b"read_ref(const int&", b"read_ref(int")):
        require(before in original, before)
        api.write_bytes(original.replace(before, after))
        cx("check", error="compiler")
        api.write_bytes(original)
    report["rejectedSignatureChanges"] = 2

    # The C++ compiler sees a different line number after declarations
    # and whitespace suppression. The translator supplies the physical map.
    probe = workspace / "source location"
    (probe / "src").mkdir(parents=True)
    shutil.copyfile(project / "cx.toml", probe / "cx.toml")
    (probe / "src/main.cpp2").write_text(
        '// #line 12345 "invented.cpp"\n\nmain: () -> int = {\n\n\n\n'
        '    return nonexistent_cpp_api(42);\n}\n', encoding="utf-8")
    error = cx("check", cwd=probe, error="compiler")
    require(any(d.get("line") == 7 and d["source"].endswith("main.cpp2")
                and d.get("locationPrecision") == "line" and d.get("generatedLocation", {}).get("line", 7) != 7
                for d in error["diagnostics"]), error)
    report["remapped"] = True

    if args.interop_only:
        report["status"] = "interop-only"
        print(json.dumps(report, sort_keys=True))
        return

    # Probe invalid samples only with check. Never execute an uninitialized read.
    samples = sorted((FIXTURES / "initialization").glob("*.cpp2"))
    samples += sorted((FIXTURES / "calls").glob("*.cpp2"))
    report["typed"] = {}
    if args.baseline_cxc:
        report["baseline"] = {}
    for sample in samples:
        folder = workspace / sample.stem
        (folder / "src").mkdir(parents=True)
        (folder / "cx.toml").write_bytes((project / "cx.toml").read_bytes())
        shutil.copyfile(sample, folder / "src/main.cpp2")
        expected = REJECTIONS.get(sample.stem)
        if expected:
            failed = cx("check", error="cppfront", cwd=folder)
            diagnostics = failed["diagnostics"]
            require(any(d["code"] == expected and d["line"] > 0
                        and d["source"].endswith("main.cpp2") for d in diagnostics),
                    sample.name, expected, failed)
            report["cases"][sample.stem] = expected
        else:
            require(cx("check", cwd=folder)["ok"], sample.name)
            require(cx("run", cwd=folder)["ok"], sample.name)
            report["cases"][sample.stem] = "ran"

        if args.oracle_root and sample.stem != "out_partial":
            invoke([oracle, "-quiet", "-clean-cpp1", "src/main.cpp2"], folder)
            if args.baseline_cxc:
                old = invoke([args.baseline_cxc, *flags[1:], "-fsyntax-only", "main.cpp"],
                             cwd=folder, expected=None)
                codes = sorted(set(re.findall(rb"\[(CX[0-9]{4})\]", old.stderr)))
                require(old.returncode == 0 or (old.returncode == 1 and codes),
                        sample.name, old.returncode, old.stderr[:1200])
                report["baseline"][sample.stem] = ",".join(code.decode() for code in codes) or "accepted"
            if sample.stem in ("out_read", "local_read", "out_branch", "out_nested") or args.strict_cxc:
                compiler = args.strict_cxc or args.cxc
                probe = invoke([compiler, *flags[1:], "-fsyntax-only", "main.cpp"],
                               cwd=folder, expected=None)
                if not expected:
                    require(probe.returncode == 0, sample.name, probe.stderr[:1600])
                if probe.returncode:
                    require(expected and expected.encode() in probe.stderr, sample.name, probe.stderr[:1600])
                    report["typed"][sample.stem] = expected
                else:
                    required = ((args.require_strict_init and expected == "CX2007")
                                or (args.require_typed_calls and expected in ("CX2001", "CX2002")))
                    require(not required, sample.name, "missing typed " + str(expected))
                    report["typed"][sample.stem] = "unproven" if expected else "accepted"
    report["status"] = "passed"
    print(json.dumps(report, sort_keys=True))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", type=Path, required=True)
    parser.add_argument("--root", type=Path, required=True, help="host CXC SDK containing its built-in Cpp2 frontend")
    parser.add_argument("--oracle-root", type=Path, help="independent upstream root with bin/cppfront")
    parser.add_argument("--strict-cxc", type=Path, help="CXC to probe all upstream-generated cases")
    parser.add_argument("--baseline-cxc", type=Path, help="record earlier CXC checks for comparison")
    parser.add_argument("--require-typed-calls", action="store_true",
                        help="require CX2001/CX2002 on independent upstream-generated C++")
    parser.add_argument("--interop-only", action="store_true",
                        help="only test ABI, mixed builds, signature errors and source maps")
    parser.add_argument("--work", type=Path, help="parent of the private temporary directory")
    parser.add_argument("--cxc", type=Path, help="compatibility spelling; must be the driver under --root")
    parser.add_argument("--nm", type=Path, help="GNU nm to compare ELF or GNU COFF symbols")
    parser.add_argument("--ar", type=Path, help="GNU ar to test interchange via static archives")
    parser.add_argument("--require-strict-init", action="store_true",
                        help="require CX2007 for both uninitialized RHS cases")
    args = parser.parse_args()
    for name in ("cx", "root", "cxc", "nm", "ar", "oracle_root", "strict_cxc", "baseline_cxc"):
        path = getattr(args, name)
        if path:
            setattr(args, name, path.resolve(strict=True))
    installed = args.root / "bin" / ("cxc.exe" if WINDOWS else "cxc")
    if args.cxc and not args.cxc.samefile(installed):
        parser.error("--cxc must be the driver under --root")
    args.cxc = installed.resolve(strict=True)
    probes = any((args.strict_cxc, args.baseline_cxc, args.require_strict_init, args.require_typed_calls))
    if (args.ar or probes) and not args.oracle_root:
        parser.error("archive and typed probes require --oracle-root and --cxc")
    if args.require_typed_calls and not args.strict_cxc:
        parser.error("--require-typed-calls requires --strict-cxc")
    if probes and args.interop_only:
        parser.error("--interop-only omits all typed probes")
    if args.work:
        args.work.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=args.work, prefix="cx cppfront abi ") as temp:
        test(args, Path(temp).resolve())


if __name__ == "__main__":
    main()
