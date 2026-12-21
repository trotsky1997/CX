#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Opt-in comparisons with pinned third-party releases on Linux.

All inputs are local archives. No updater or package manager runs. Original
project scripts run only in a separate reference tree. Use --list to inspect
the exact source URLs and SHA-256 commitments before running this test.
"""
import argparse
import hashlib
import io
import json
import os
from pathlib import Path, PurePosixPath
import re
import shlex
import shutil
import subprocess
import sys
import tarfile
import tempfile


# Submodule commits are taken from the Xmake v3.1.2 source tree.
PINS = {
    "ninja": ("ninja-build/ninja", "v1.12.1",
              "821bdff48a3f683bc4bb3b6f0b5fe7b2d647cf65d52aeb63328c91a6c6df285a"),
    "xmake": ("xmake-io/xmake", "v3.1.2",
              "dc7f454725224f4d55f5ac233cb8286fe79fdd4aab0c2eab49fef56030a5cc08"),
    "sv": ("xmake-io/xmake-core-sv", "bbfd064c5e86cd1fe289e365ec0f0e7d45c40c0a",
           "db761a3434f77437cd3a783123cb3b5f50a7e7b3658f6ac4511dcc0f07682c23"),
    "lz4": ("xmake-io/xmake-core-lz4", "ebb370ca83af193212df4dcbadcc5d87bc0de2f0",
            "d5f55838bc07812b35b801e8658fd7ec55143b93c972137cec3eadd94bfa48ee"),
}


def pin(name):
    repo, ref, digest = PINS[name]
    target = ("refs/tags/" if ref.startswith("v") else "") + ref
    return {"file": f"{repo.split('/')[-1]}-{ref}.tar.gz", "sha256": digest,
            "url": f"https://codeload.github.com/{repo}/tar.gz/{target}"}


def require(test, message):
    if not test:
        raise RuntimeError(str(message)[:1100])


def sha(data):
    return hashlib.sha256(data).hexdigest()


def unpack(archives, name, target):
    spec = pin(name)
    file = archives / spec["file"]
    require(file.is_file() and not file.is_symlink() and file.stat().st_size < 32 * 1024 * 1024,
            f"Supply a local regular release archive {spec['file']}")
    payload = file.read_bytes()
    require(sha(payload) == spec["sha256"], f"Archive mismatch for {spec['file']}")
    with tarfile.open(mode="r:gz", fileobj=io.BytesIO(payload)) as release:
        for entry in release:
            key = PurePosixPath(entry.name)
            require(not key.is_absolute() and ".." not in key.parts and "\\" not in entry.name,
                    ("unsafe archive entry", key))
            if not entry.isfile():
                continue
            if name == "xmake" and not entry.name.endswith("/core/src/lz4/xmake.lua"):
                continue
            dest = target / key.name if name == "xmake" else target.joinpath(*key.parts[1:])
            dest.parent.mkdir(exist_ok=True, parents=True)
            with dest.open("xb") as output, release.extractfile(entry) as source:
                shutil.copyfileobj(source, output)
            dest.chmod(0o755 if entry.mode & 0o111 else 0o644)


def inventory(root):
    return {p.relative_to(root).as_posix(): sha(p.read_bytes())
            for p in root.rglob("*") if p.is_file()}


def clean(text):
    return re.sub(r"\x1b\[[0-9;]*[mK]", "", text.decode("utf8", "replace"))


class Trial:
    def __init__(self, args, root, name):
        self.args, self.root = args, root
        self.original = root / "reference"
        self.source = root / "source"
        self.out = root / "candidate"
        self.empty = root / "no-tools"
        self.empty.mkdir(parents=True)
        self.flags = []
        self.env = {k: v for k, v in os.environ.items() if not k.startswith("CX_")}
        self.env.update(HOME=str(root), XDG_CONFIG_HOME=str(root / "config"),
                        XDG_CACHE_HOME=str(root / "cache"), TMPDIR=str(root),
                        XMAKE_GLOBALDIR=str(root / "global"), XMAKE_CONFIGDIR=str(root / "xconfig"),
                        NO_COLOR="1", XMAKE_NOCOLOR="y", CCACHE_DISABLE="1",
                        CX_SDK_STORE=str(root / "sdk"), CX_TARGET_STORE=str(root / "targets"))
        if args.cxc:
            self.env["CX_CXC"] = str(args.cxc)
        self.sources = ["xmake", "lz4"] if name == "lz4" else [name]
        for source in self.sources:
            unpack(args.archives, source, self.source / "lz4" if source == "lz4" else self.source)
        shutil.copytree(self.source, self.original)
        self.report = {"name": name, "archives": {item: pin(item)["sha256"] for item in self.sources},
                       "checks": [], "commands": 0}

    def run(self, cwd, *argv, expected=0, static=False, stdin=None):
        env = self.env
        if static:
            env = dict(env, PATH=str(self.empty))
            env.pop("CX_CXC", None)
        proc = subprocess.run(argv, cwd=cwd, env=env, capture_output=True, input=stdin, timeout=1800)
        self.report["commands"] += 1
        if proc.returncode != expected:
            raise RuntimeError((argv, proc.returncode, proc.stdout[-420:], proc.stderr[-1100:]))
        return proc.stdout

    def check(self, condition, message, detail=None):
        require(condition, (message, detail))
        self.report["checks"].append(message)

    def migrate(self, *argv):
        return json.loads(self.run(self.source, self.args.cx, "migrate", *argv, "--json", static=True))

    def prepare(self, language, *argv):
        before = inventory(self.source)
        report = self.migrate(language, *argv)
        self.check(report["schema"] == "cx.migration.ir/1", "source interpretation")
        self.migrate(language, *argv, "--out", self.out)
        self.migrate("diff", self.out)
        self.check(inventory(self.source) == before, "read-only source with no upstream tools on PATH")
        return {item["name"]: item for item in report["builds"][0]["configs"][0]["targets"]}

    def build(self, release=False):
        profile = ("--release",) if release else ()
        build = json.loads(self.run(self.out, self.args.cx, "build", "--workspace", "--offline",
                                    "-j", "1", "--json", *profile))
        return build


    def compare_units(self, build, original, keys):
        actual = {}
        for unit in build["units"]:
            source = Path(unit["source"]).relative_to(self.out).as_posix()
            require(source not in actual, ("duplicate compile", source))
            actual[source] = unit["arguments"]
        self.check(set(actual) == set(original), "compiled translation units",
                   sorted(set(actual) ^ set(original)))
        self.report["translationUnits"] = len(original)

        def flags(tokens):
            return sorted(x for x in tokens if any(x.startswith(prefix) for prefix in keys))

        for path, expected in original.items():
            left, right = flags(expected), flags(actual[path])
            require(left == right, (path, "compiler settings differ", left, right))
        self.check(True, "per-file flags, definitions and include directories")
        self.report["comparedOptions"] = list(keys)
        self.report["sourceNames"] = sorted(actual)

    def output(self, left, right, label, *args, stdin=None):
        original = self.run(left.parent, left, *args, stdin=stdin)
        migrated = self.run(right.parent, right, *args, stdin=stdin)
        self.check(original == migrated, f"{label} exit and output",
                   (original[:150], migrated[:150]))
        self.report.setdefault("observations", {})[label] = {
            "size": len(original), "sha256": sha(original)}
        return original

    def xmake(self, name):
        require(self.args.xmake, "select a local Xmake binary with --xmake")
        settings = ["--config", "Debug"]
        if name == "sv":
            settings.extend(("--target", "check", "-Dkind=static"))
        targets = self.prepare("xmake", *settings)
        build = self.build()
        original = self.original
        exe = self.args.xmake
        self.run(original, exe, "f", "-c", "-y", "-m", "debug", "-k", "static")
        log = clean(self.run(original, exe, "-j1", "-v", "--all"))
        original_units, links = {}, {}
        for line in log.splitlines():
            if " -c " not in line and " -o " not in line:
                continue
            command = shlex.split(line)
            if "-c" in command and "-o" in command:
                for item in command:
                    if item.endswith(".c"):
                        original_units[item] = command
            elif "-o" in command:
                filename = Path(command[command.index("-o") + 1]).name
                links[filename] = [x[2:] for x in command if x.startswith("-l")]
        keys = ("-D", "-I", "-Wall", "-Werror")
        if name == "sv":
            keys += ("-std=", "-O", "-g")
        else:
            self.report["implicitDefaults"] = ["C dialect", "optimization"]
        self.compare_units(build, original_units, keys)
        expected = {"sv", "usage_test", "semvers_test", "match_test", "version_test",
                    "comp_test", "range_test", "utils_test"} if name == "sv" else {"lz4"}
        self.check(set(build["outputs"]) == set(targets) == expected, "target identities")
        self.report["targets"] = sorted(expected)
        self.check(set(links) == expected - {name}, "reference executable set", sorted(links))
        lib, = (original / "build").rglob("lib" + name + ".a")
        migrated_lib = Path(build["outputs"][name])
        self.check(lib.name == migrated_lib.name, "static archive name")
        if name == "sv":
            suite = json.loads(self.run(self.out, self.args.cx, "test", "--workspace", "--offline",
                                        "-j", "1", "--json"))
            self.check(suite["passed"] == 7 and not suite["failed"] and not suite["skipped"] and
                       set(suite["cases"]) == {f"{t}/check.{t}" for t in links},
                       "seven run-task tests in the native workspace")
            self.report["tests"] = suite["passed"]
            for target, order in sorted(links.items()):
                reified = targets[target]
                self.check(order == reified["linkOrder"] == build["linkDetails"][target]["libraries"]
                           == ["sv"], f"{target} local library order")
                self.check(reified["tests"][0]["origin"]["file"] == "test/xmake.lua",
                           f"{target} task location")
                self.output(lib.parent / target, Path(build["outputs"][target]), target)
            return

        self.check(not any(s.endswith("/lz4file.c") for s in original_units),
                   "Xmake file exclusion")
        # Compile the same independent C client against both static archives.
        src = self.root / "roundtrip.c"
        src.write_text(r'''#include <lz4.h>
#include <stdio.h>
#include <string.h>
int main(void) {
    const char raw[] = "violet/teal/violet/teal/violet/teal";
    char zipped[128], unpacked[sizeof raw];
    int n = LZ4_compress_default(raw, zipped, sizeof raw, sizeof zipped);
    if (n <= 0 || LZ4_decompress_safe(zipped, unpacked, n, sizeof raw) != sizeof raw ||
        memcmp(raw, unpacked, sizeof raw)) return 1;
    printf("%d %s\n", n, unpacked);
    return 0;
}
''', encoding="utf8")
        for directory, archive in [(original, lib), (self.out, migrated_lib)]:
            self.run(directory, self.args.cxc or "cxc", "-x", "c", "-std=c99", "-Ilz4/lib",
                     src, "-x", "none", archive, "-o", "roundtrip")
        self.output(original / "roundtrip", self.out / "roundtrip", "archive roundtrip")


    def ninja(self):
        original = self.original
        for key in ("CC", "CXX", "AR", "CFLAGS", "CXXFLAGS", "LDFLAGS"):
            self.env.pop(key, None)
        # Generate an upstream graph in the reference tree. The empty PATH
        # selects the parser sources shipped in this release even with re2c
        # installed. Neither this Python script nor inline.sh is run by CX.
        self.run(original, sys.executable, "-B", "configure.py", "--with-python=python3", static=True)
        shutil.copyfile(original / "build.ninja", self.source / "build.ninja")
        rules = self.root / "embed.toml"
        rules.write_text("""[embed.inline]
format = "c-hex-string"
script = "src/inline.sh"
sha256 = "261c279f257152c42c150d6023651d798a3afbd7f0719123d88fc55f8af07233"
""", encoding="utf8")
        targets = self.prepare("ninja", "--target", "ninja", "--rules", rules, "--config", "Release")
        self.run(original, "ninja", "-j1", "ninja")
        commands = clean(self.run(original, "ninja", "-t", "commands", "ninja"))
        original_units = {}
        for line in commands.splitlines():
            command = shlex.split(line)
            if "-c" in command and "-o" in command:
                source = command[command.index("-c") + 1]
                require(source not in original_units, ("unexpected duplicate compilation", source))
                original_units[source] = command
        link = shlex.split(commands.splitlines()[-1])
        self.check("-Lbuild" in link and "-lninja" in link, "reference local library lookup")
        archive = "build/libninja.a"
        self.check(set(targets) == {"ninja", archive} and targets["ninja"]["linkOrder"] == [archive],
                   "same base name for application and static archive", sorted(targets))
        self.check(any(u.get("flag") == "-lninja" and u.get("archive") == archive
                       for u in targets["ninja"]["uses"]), "resolved -lninja in the build graph")
        header = "build/browse_py.h"
        actual = (self.out / "cx-generated" / header).read_bytes()
        self.check(actual == (original / header).read_bytes(), "byte-exact reference header")
        self.report["embeddedHeader"] = {"name": header, "sha256": sha(actual), "size": len(actual)}
        self.check(not (self.source / header).exists() and not (self.out / "src/inline.sh").exists(),
                   "generator stays in the reference tree")
        build = self.build(release=True)
        self.report["targets"] = sorted(targets)
        outputs = build["outputs"]
        core, = [key for key in outputs if key != "ninja"]
        self.check(Path(outputs[core]).name == Path(archive).name and
                   build["linkDetails"]["ninja"]["libraries"] == [core],
                   "native link order and archive name", list(outputs))
        keys = ("-std=", "-Wall", "-Wextra", "-Wno-", "-fno-exceptions", "-fno-rtti",
                "-fvisibility=", "-O", "-D", "-I.", "-g")
        self.compare_units(build, original_units, keys)
        embedded = [Path(u["source"]).name for u in build["units"] if "-Icx-generated" in u["arguments"]]
        self.check(embedded == ["browse.cc"], "generated include restricted to the consumer")
        left, right = original / "ninja", Path(outputs["ninja"])
        self.check(self.output(left, right, "version", "--version").strip() == b"1.12.1",
                   "release version")
        # Both programs must resolve the same expansion and prerequisite
        # order in a small separate graph. Neither invokes a graph command.
        sample = self.root / "dry-run.ninja"
        sample.write_text("""rule show
  command = echo $text $in > $out
build seed: show
  text = first
build final: show seed
  text = next
default final
""", encoding="utf8")
        out = self.output(left, right, "expanded commands", "-f", sample, "-t", "commands", "final")
        self.check(b"first" in out and b"next seed" in out, "dependency order and substitution")
        self.output(left, right, "dry run", "-f", sample, "-n", "-v", "final")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--list", action="store_true", help="print expected archives without running anything")
    parser.add_argument("--cx", type=Path)
    parser.add_argument("--cxc", type=Path)
    parser.add_argument("--xmake", type=Path)
    parser.add_argument("--archives", type=Path)
    parser.add_argument("--work", type=Path)
    parser.add_argument("--case", choices=("sv", "lz4", "ninja"), action="append")
    parser.add_argument("--out", type=Path)
    args = parser.parse_args()
    if args.list:
        print(json.dumps({name: pin(name) for name in PINS}, indent=2))
        return
    if not sys.platform.startswith("linux"):
        parser.error("the reference compiler flag comparison requires Linux")
    if not args.cx or not args.archives or not args.work:
        parser.error("provide --cx, --archives and --work to run reference builds")
    args.work.mkdir(parents=True, exist_ok=True)
    args.cx = args.cx.resolve(strict=True)
    if args.cxc:
        args.cxc = args.cxc.resolve(strict=True)
    if args.xmake:
        args.xmake = args.xmake.resolve(strict=True)
    summary = {"format": "cx-migration-projects/1", "platform": sys.platform, "results": []}
    for name in args.case or ["sv", "lz4", "ninja"]:
        with tempfile.TemporaryDirectory(dir=args.work, prefix="reference " + name + " ") as tmp:
            trial = Trial(args, Path(tmp).resolve(), name)
            if name == "ninja":
                trial.ninja()
            else:
                trial.xmake(name)
            summary["results"].append(trial.report)
            print(f"{name} passed {len(trial.report['checks'])} checks "
                  f"over {trial.report['translationUnits']} units and "
                  f"{len(trial.report['targets'])} targets", flush=True)
    if args.out:
        args.out.write_text(json.dumps(summary, indent=2) + "\n", encoding="utf8")


if __name__ == "__main__":
    main()
