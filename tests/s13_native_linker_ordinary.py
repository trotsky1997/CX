#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Explicit ordinary Native archive/link transaction witness, not a Strict fallback."""
import json
from pathlib import Path
import re
import shutil
import subprocess
import time

from s01_native_first_dogfood_cli import absolute, exec_receipts, flag_path, FORBIDDEN
from s13_native_linker_observe import accepted_link_facts, archive_observation

NEGATIVE_DIAGNOSTICS = {
    "unresolved": re.compile(r"(?m)^ERROR: undefined symbol: archive_payload \(referenced from [^\r\n]+/libwitness\.a\(bridge\.o\)\)$"),
    "duplicate": re.compile(r"(?m)^ERROR: duplicate symbol: main(?:\s|\(|$)"),
    "wrong-format": re.compile(r"(?m)^ERROR: .*not an ELF object.*$"),
}


def require_preserved(image, report, previous_image, previous_report):
    assert image.read_bytes() == previous_image and report.read_bytes() == previous_report


def ordinary_archive_link(cxc, ar, root, env, strace, receipt_dir=None):
    work = root / "ordinary-link-output"
    work.mkdir()
    source = root / "ordinary-native"
    observed = []
    started = time.monotonic()
    executable = work / "ordinary-archive"
    fresh_executable = work / "ordinary-fresh"
    facts_path = work / "ordinary-archive.json"
    fresh_facts = work / "ordinary-fresh.json"
    archive = work / "libwitness.a"

    def step(label, argv, expected, category):
        trace = work / (label + ".exec")
        result = subprocess.run([strace, "-f", "-e", "trace=execve", "-s", "16384", "-o", str(trace),
                                 *map(str, argv)], cwd=root, env=env, text=True, capture_output=True, timeout=180)
        rows = exec_receipts(trace.read_text())
        if receipt_dir:
            shutil.copyfile(trace, receipt_dir / trace.name)
            for suffix, content in ((".stdout", result.stdout), (".stderr", result.stderr),
                                    (".exit", str(result.returncode))):
                (receipt_dir / (label + suffix)).write_text(content)
        assert rows and (result.returncode != 0 if expected is None else result.returncode == expected), (label, result, rows)
        for row in rows:
            exe = absolute(row["exe"], root)
            assert not FORBIDDEN.search(exe.name) and exe.name not in ("as", "llvm-as"), row
            if exe == ar:
                assert category == "archive", row
        compiles = [r["argv"] for r in rows if absolute(r["exe"], root) == cxc and "-c" in r["argv"]]
        links = [r["argv"] for r in rows if absolute(r["exe"], root) == cxc and "--linker=cxclinker" in r["argv"]]
        archives = [r["argv"] for r in rows if absolute(r["exe"], root) == ar]
        apps = [r for r in rows if absolute(r["exe"], root) in (executable, fresh_executable)]
        counts = {"nativeCompileInvocations": len(compiles), "nativeInternalLinkInvocations": len(links),
                  "archivePackInvocations": len(archives), "appInvocations": len(apps)}
        expected_counts = {"nativeCompileInvocations": int(category == "compile"),
                           "nativeInternalLinkInvocations": int(category == "link"),
                           "archivePackInvocations": int(category == "archive"),
                           "appInvocations": int(category == "run")}
        assert counts == expected_counts, (label, counts, rows)
        observed.append({"step": label, **counts})
        return result, compiles, links, archives

    objects = {}
    for name in ("consumer", "payload", "bridge", "unused", "duplicate"):
        obj = work / (name + ".o")
        inp = source / (name + ".cpp")
        _, actual, _, _ = step("compile-" + name,
            [cxc, "--backend=native", "--compile-device=cpu", "-std=c++26", "-nostdinc", "-nostdinc++",
             "-O0", "-x", "c++", "-c", inp, "-o", obj], 0, "compile")
        cmd = actual[0]
        assert "--backend=native" in cmd and "--strict" not in cmd and "-std=c++26" in cmd
        assert str(inp) in cmd and flag_path(cmd, "-o", root) == obj and obj.read_bytes()[:4] == b"\x7fELF"
        assert not Path(str(obj) + ".native-safety.jsonl").exists()
        objects[name] = obj
        if receipt_dir:
            shutil.copyfile(obj, receipt_dir / obj.name)

    def pack(label, output, names):
        members = [objects[name] for name in names]
        _, _, _, actual = step(label, [ar, "rcs", output, *members], 0, "archive")
        assert actual[0][1:] == ["rcs", str(output), *map(str, members)] and output.is_file(), actual
        if receipt_dir:
            shutil.copyfile(output, receipt_dir / (label + ".a"))

    # Real archive order forces selection to find a transitive dependency
    # earlier in the indexed archive. The unused member has a genuine
    # unresolved reference and must not be pulled in.
    pack("pack-good", archive, ["payload", "bridge", "unused"])
    good_archive = work / "saved-good.a"
    shutil.copyfile(archive, good_archive)
    object_bytes = {obj.name: obj.read_bytes() for obj in objects.values()}
    archive_witness = archive_observation(archive.read_bytes(), object_bytes)

    def link(label, extra=(), output=executable, report=facts_path, allow_failure=False):
        inputs = [objects["consumer"], *extra, archive]
        argv = [cxc, *inputs, "--backend=native", "--compile-device=cpu", "--linker=cxclinker",
                "--link-facts", report, "-o", output]
        result, _, actual, _ = step(label, argv, None if allow_failure else 0, "link")
        cmd = actual[0]
        assert "--backend=native" in cmd and "--linker=cxclinker" in cmd and "-c" not in cmd
        assert flag_path(cmd, "-o", root) == output and flag_path(cmd, "--link-facts", root) == report
        assert {absolute(arg, root) for arg in cmd if Path(arg).suffix in (".o", ".a")} == set(inputs)
        if allow_failure:
            return result
        raw = json.loads(report.read_text())
        image = accepted_link_facts(raw, output.read_bytes(), 1, 2)
        assert raw["proof"]["objects"] >= 3 and raw["proof"]["inputRelocationsChecked"] > 0, raw
        if receipt_dir:
            shutil.copyfile(report, receipt_dir / (label + ".facts.json"))
        return {"nativeLink": raw, "image": image}

    def run(label, output=executable):
        step(label, [output], 42, "run")

    stages = {"good": link("good-link")}
    run("good-run")

    def fail_existing(case, extra=()):
        previous_image, previous_report = executable.read_bytes(), facts_path.read_bytes()
        result = link(case + "-link", extra, allow_failure=True)
        output = result.stderr + "\n" + result.stdout
        assert NEGATIVE_DIAGNOSTICS[case].search(output), (case, output)
        # The valid prior publication is unchanged, but is never invoked
        # following a failed replacement. No newly accepted image/report.
        require_preserved(executable, facts_path, previous_image, previous_report)
        return {"actualDiagnostic": NEGATIVE_DIAGNOSTICS[case].search(output).group(0),
                "previousImageUnchanged": True, "previousReportUnchanged": True,
                "newPublication": False, "staleExecuted": False}

    # A genuinely indexed archive lacking the data provider, not a forged
    # object or malformed executable. Restore the same archive path.
    missing = work / "missing-payload.a"
    pack("pack-missing", missing, ["bridge", "unused"])
    shutil.copyfile(missing, archive)
    negatives = {"unresolved": fail_existing("unresolved")}
    shutil.copyfile(good_archive, archive)
    stages["unresolvedRestored"] = link("unresolved-restored-link")
    run("unresolved-restored-run")

    negatives["duplicate"] = fail_existing("duplicate", (objects["duplicate"],))
    stages["duplicateRestored"] = link("duplicate-restored-link")
    run("duplicate-restored-run")

    # Inert text in an .o file tests wrong file kind only. The invalid
    # input is not executable and is never run. Test a fresh destination
    # to prove failed loading cannot publish either output or acceptance.
    invalid = work / "wrong-kind.o"
    invalid.write_bytes(b"ordinary inert text, not an object\n")
    result = link("wrong-format-link", (invalid,), fresh_executable, fresh_facts, allow_failure=True)
    output = result.stderr + "\n" + result.stdout
    assert NEGATIVE_DIAGNOSTICS["wrong-format"].search(output), output
    assert not fresh_executable.exists() and not fresh_facts.exists()
    negatives["wrong-format"] = {
        "actualDiagnostic": NEGATIVE_DIAGNOSTICS["wrong-format"].search(output).group(0),
        "newImageAbsent": True, "newReportAbsent": True, "newPublication": False, "staleExecuted": False}
    stages["wrongFormatRestored"] = link("wrong-format-restored-link", (), fresh_executable, fresh_facts)
    run("wrong-format-restored-run", fresh_executable)
    return {"ordinaryNative": True, "strictProofClaimed": False, "fallback": False,
            "archiveWitness": archive_witness, "linkedStages": stages,
            "failedLinks": negatives, "programExit": 42, "recoveredExit": 42,
            "elapsedSeconds": time.monotonic() - started,
            "observedWork": {"steps": observed, **{key: sum(step[key] for step in observed)
                for key in ("nativeCompileInvocations", "nativeInternalLinkInvocations",
                            "archivePackInvocations", "appInvocations")}}}
