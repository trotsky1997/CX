#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Build and observe the two typed Cap'n Proto CLI location maps using ordinary Native."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import resource
import subprocess
import time


ROOT = Path(__file__).resolve().parents[1]
TABLE = "src/capnp_cli_location.hpp"
PRODUCER = "tools/capnp_cli_mapping.cpp"
OWNERS = {"schema": "schema", "interface": "interface_model"}


def require(ok, message):
    if not ok:
        raise ValueError(message)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def publish(path, data):
    temporary = path.with_suffix(".pending")
    temporary.write_text(json.dumps(data, indent=2, sort_keys=True) + "\n")
    temporary.replace(path)


def current(dependencies):
    """Require content identities and the actual search outcomes, including misses."""
    require(dependencies["accepted"] and dependencies["complete"] and dependencies["cacheable"]
            and dependencies["target"] == "linux-x64" and dependencies["safety"] == "ordinary-native"
            and dependencies["inputIdentities"] == len(dependencies["inputs"]), "incomplete input facts")
    for row in dependencies["inputs"]:
        path = Path(row["path"])
        require(path.is_file() and path.stat().st_size == row["bytes"] and
                digest(path) == row["sha256"], f"stale or missing input {path}")
    for probe in dependencies["includeProbes"]:
        path = Path(probe["path"])
        require(path.is_file() == probe["opened"], f"include lookup changed for {path}")


def validate(row):
    dependencies = Path(row["dependencies"])
    require(digest(dependencies) == row["dependenciesSha256"], "input evidence changed")
    current(json.loads(dependencies.read_bytes()))


class Collector:
    def __init__(self, args, source=ROOT):
        self.root = source.resolve()
        self.compiler = args.compiler.resolve(strict=True)
        self.libc = args.libc.resolve(strict=True)
        self.runner = [args.runner.resolve(strict=True)] if args.runner else []
        self.sysroot = self.compiler.parent.parent / "sysroot"
        self.out = args.directory.resolve()
        self.out.mkdir(parents=True, exist_ok=False)
        self.base = [self.compiler, "--backend=native", "--target=linux", "--compile-device=cpu",
                     "-std=c++29", f"--sysroot={self.sysroot}", "--sdk-component=freestanding-runtime",
                     "-ffreestanding", "-D__CX_NATIVE_SYSTEM_ABI__=1", "-O0", "-fno-strict-aliasing",
                     "-I", self.root / "support", "-I", self.root / "examples/core-next/compat",
                     "-I", self.root / "third_party/include", "-I", self.root / "src"]
        self.identity = {str(p): digest(p) for p in
                         [Path(__file__).resolve(), self.compiler, self.libc, *self.runner]}

    def run(self, label, argv, expected=0):
        command = list(map(str, [*self.runner, *argv]))
        env = {"LC_ALL": "C", "NO_COLOR": "1"}
        if self.runner:
            env.update(HOME=os.environ["HOME"], PATH=os.environ["PATH"])
            for key in ("XDG_RUNTIME_DIR", "CONTAINERD_ADDRESS", "CONTAINERD_NAMESPACE"):
                if key in os.environ:
                    env[key] = os.environ[key]
        before = resource.getrusage(resource.RUSAGE_CHILDREN)
        start = time.monotonic_ns()
        result = subprocess.run(command, cwd=self.out, capture_output=True, timeout=180, env=env)
        after = resource.getrusage(resource.RUSAGE_CHILDREN)
        publish(self.out / (label + ".action.json"), {
            "argv": command, "cwd": str(self.out), "environment": env, "rc": result.returncode,
            "wallNs": time.monotonic_ns() - start,
            "observerChildrenCpuSeconds": after.ru_utime + after.ru_stime - before.ru_utime - before.ru_stime,
            "observerChildrenMaxRssKiB": after.ru_maxrss,
            "stdout": result.stdout.decode(), "stderr": result.stderr.decode(errors="replace")})
        require(result.returncode == expected, f"{label}: {result.returncode} {result.stderr.decode(errors='replace')}")
        return result.stdout

    def compile(self, label, source, flags=(), reject=False):
        obj = self.out / (label + ".o")
        diag = self.out / (label + ".diagnostics.json")
        deps = self.out / (label + ".dependencies.json")
        require(not obj.exists() and not diag.exists(), f"duplicate action {label}")
        self.run(label, [*self.base, *flags, f"--dependency-facts={deps}", f"--diagnostic-facts={diag}",
                         "-c", source, "-o", obj], int(reject))
        diagnostics = json.loads(diag.read_bytes())
        require(diagnostics["complete"] and diagnostics["accepted"] != reject and
                diagnostics["source"] == str(source), "wrong diagnostic identity")
        if reject:
            require(not obj.exists() and diagnostics["diagnosticCount"] > 0, "rejection published an object")
            return diagnostics["diagnostics"][0]
        facts = json.loads(deps.read_bytes())
        require(facts["source"] == str(source) and facts["object"] == str(obj) and
                facts["objectBytes"] == obj.stat().st_size and facts["cxxEdition"] == 29, "wrong object identity")
        current(facts)
        return obj, facts

    def execute(self, label, objects):
        image = self.out / (label + ".app")
        facts = self.out / (label + ".proof.json")
        self.run(label + "-link", [*self.base, *objects, "--linker=cxclinker",
                                   f"--native-shared-library={self.libc}", "--link-facts", facts, "-o", image])
        proof = json.loads(facts.read_bytes())["proof"]
        require(proof["accepted"] and proof["validatedInputs"] and proof["validatedImage"] and
                proof["sharedReadback"] and proof["sdkSysroot"] == str(self.sysroot) and
                [(r["path"], r["sha256"]) for r in proof["sharedLibraries"]] ==
                [(str(self.libc), self.identity[str(self.libc)])], "wrong Native link")
        return self.run(label + "-run", [image])

    def observe(self, label, owner, reject=False):
        flags = ["-DCX_MAP_INTERFACE=1"] if owner == "interface" else []
        built = self.compile(label, self.root / PRODUCER, flags, reject)
        if reject:
            return built
        obj, facts = built
        inputs = {row["path"]: row["sha256"] for row in facts["inputs"]}
        model = self.root / f"support/cx/model/capnp_{owner}.hpp"
        require(all(str(path) in inputs for path in [model, self.root / TABLE, self.root / PRODUCER]),
                "missing production owner")
        output = self.execute(label, [obj])
        mapping = json.loads(output)
        fields = mapping["fields"]
        require(mapping["version"] == 1 and mapping["owner"] == f"cx::model::capnp::{OWNERS[owner]}::Location"
                and mapping["count"] == len(fields) == len(mapping["projection"])
                and {f["key"] for f in fields} == set(mapping["projection"]), "invalid projection")
        current(facts)
        require(all(digest(Path(p)) == sha for p, sha in self.identity.items()), "tool or libc changed")
        dependencies = self.out / (label + ".dependencies.json")
        return {"action": label, "map": mapping, "fieldCount": mapping["count"],
                "inputCount": len(inputs), "probeCount": len(facts["includeProbes"]),
                "mapSha256": hashlib.sha256(output).hexdigest(), "objectSha256": digest(obj),
                "dependencies": str(dependencies), "dependenciesSha256": digest(dependencies),
                "producerSha256": inputs[str(self.root / PRODUCER)],
                "mappingHeaderSha256": inputs[str(self.root / TABLE)]}

    def generate(self, label):
        rows = {owner: self.observe(label + "-" + owner, owner) for owner in OWNERS}
        for row in rows.values():
            validate(row)
        receipt = {"schema": "cx.capnp-cli-maps.v1", "tools": self.identity, "owners": rows}
        publish(self.out / (label + ".maps.json"), receipt)
        return rows


def arguments():
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("compiler", "libc", "directory"):
        parser.add_argument("--" + option, type=Path, required=True)
    parser.add_argument("--runner", type=Path)
    return parser


if __name__ == "__main__":
    observer = Collector(arguments().parse_args())
    observer.generate("current")
    print(observer.out / "current.maps.json")
