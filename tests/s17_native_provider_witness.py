#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Ordinary C-linkage object witness; deliberately never imports a BMI."""
import json
from pathlib import Path
import shutil
import time

from s01_native_first_dogfood_cli import absolute, flag_path
from s12_native_abi_elf import inspect_external_pair
from s13_native_linker_observe import accepted_link_facts
from s15_native_sdk_layout import sdk_link_proof
from s15_native_sdk_trace import operations, step


class ProviderWitness:
    def __init__(self, driver, project, sdk_root, env, strace, receipts):
        self.driver, self.project, self.sdk_root = driver, project, sdk_root
        self.env, self.strace, self.receipts = env, strace, receipts
        self.work = project / "ordinary-witness"
        self.work.mkdir()
        self.obj = self.work / "witness.obj"
        self.exe = self.work / "provider-object-witness"
        self.facts = self.work / "witness-link.json"
        self.sysroot = f"--sysroot={sdk_root / 'sysroot'}"
        self.actions = []
        self.started = time.monotonic()

    def action(self, label, argv, expected, kind):
        start = time.monotonic()
        result, records = step(label, self.strace, argv, self.project, self.env, self.receipts)
        assert result.returncode == expected, (label, result)
        for row in records:
            exe = absolute(row["exe"], self.project)
            if exe.name in ("cxc", "cxcfronted"):
                assert exe == self.driver, row
            assert not any(arg.startswith(("--module-provider", "--module-bmi", "--module-import", "-fmodule-file", "-fmodule-mapper"))
                           for arg in row["argv"]), row
        counts = operations(records, self.project, self.exe.name)
        assert counts == {"nativeCompileInvocations": int(kind == "compile"),
                          "nativeInternalLinkInvocations": int(kind == "link"),
                          "appInvocations": int(kind == "run")}, (counts, records)
        self.actions.append({"step": label, "elapsedSeconds": time.monotonic() - start, **counts})
        matching = [r["argv"] for r in records if absolute(r["exe"], self.project) == self.driver]
        assert len(matching) == int(kind != "run"), records
        return matching[0] if matching else None

    def compile(self):
        source = self.project / "witness.cpp"
        actual = self.action("ordinary-witness-compile", [self.driver, "--backend=native", "--compile-device=cpu",
            "-std=c++26", "-nostdinc", "-nostdinc++", "-O0", self.sysroot, "-x", "c++",
            "-c", source, "-o", self.obj], 0, "compile")
        assert "--strict" not in actual and "--backend=native" in actual and self.sysroot in actual
        assert str(source) in actual and flag_path(actual, "-o", self.project) == self.obj
        assert self.obj.read_bytes()[:4] == b"\x7fELF"
        if self.receipts:
            shutil.copyfile(self.obj, self.receipts / self.obj.name)

    def link_run(self, label, provider_object):
        # The accepted exact provider object is the input; no BMI argument,
        # no source recompilation, no semantic importer.
        assert provider_object.is_file()
        identity = inspect_external_pair(self.obj.read_bytes(), provider_object.read_bytes(), "public_choose")
        actual = self.action(label + "-ordinary-link", [self.driver, self.obj, provider_object,
            "--backend=native", "--compile-device=cpu", "--linker=cxclinker", self.sysroot,
            "--link-facts", self.facts, "-o", self.exe], 0, "link")
        assert self.sysroot in actual and "--backend=native" in actual
        assert {absolute(arg, self.project) for arg in actual if Path(arg).suffix in (".o", ".obj")} == {self.obj, provider_object}
        assert flag_path(actual, "-o", self.project) == self.exe
        raw = json.loads(self.facts.read_text())
        image = accepted_link_facts(raw, self.exe.read_bytes(), 1, 0)
        sdk_link_proof(raw, self.sdk_root, 0)
        if self.receipts:
            shutil.copyfile(self.facts, self.receipts / (label + ".ordinary-link.json"))
        self.action(label + "-ordinary-run", [self.exe], 42, "run")
        return {"crossTuCLinkageWitness": identity, "nativeLink": raw, "image": image,
                "ordinaryNative": True, "strictExternalCallClaimed": False,
                "bmiImported": False, "programExit": 42}

    def observation(self):
        return {"elapsedSeconds": time.monotonic() - self.started,
                "observedWork": {"steps": self.actions, **{key: sum(row[key] for row in self.actions) for key in
                    ("nativeCompileInvocations", "nativeInternalLinkInvocations", "appInvocations")}}}
