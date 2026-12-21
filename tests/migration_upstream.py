#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Opt-in comparisons with pinned third-party releases on Linux and Windows.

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
    "brotli": ("google/brotli", "v1.1.0",
               "e720a6ca29428b803f4ad165371771f5398faba397edf6778837a18599ea13ff"),
    "lz4-cmake": ("lz4/lz4", "v1.10.0",
                  "537512904744b35e232912055ccf8ec66d768639ff3abe5788d90d792ec5f48b"),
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
        require(not any(self.empty.iterdir()), "interpreter PATH must be empty")
        self.report["interpreterToolPathEntries"] = 0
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
        keys = ("-D", "-I", "-Wall", "-Werror", "-m64")
        if name == "sv":
            keys += ("-std=", "-O", "-g")
        else:
            self.report["implicitDefaults"] = ["C dialect", "optimization"]
        self.compare_units(build, original_units, keys)
        # Export the real command database in the reference tree. The two
        # trees share the pinned inputs. The verifier only reads this file.
        record_dir = self.root / "commands"
        record_dir.mkdir()
        self.run(original, exe, "project", "-k", "compile_commands", record_dir)
        exported = record_dir / "compile_commands.json"
        exported_digest = sha(exported.read_bytes())
        rows = json.loads(exported.read_bytes())
        # The receipt binds the original workspace path. Relocate only each
        # working directory, never the command or source operand, from the
        # reference copy to its byte-identical, unconfigured source tree.
        for row in rows:
            item = Path(row["file"])
            require(Path(row["directory"]) == original and not item.is_absolute() and
                    ".." not in item.parts and
                    (original / item).read_bytes() == (self.source / item).read_bytes(),
                    ("unexpected Xmake source location", row))
            row["directory"] = str(self.source)
        self.report["databaseAdjustment"] = "directory field only, source digests identical"
        database = record_dir / "relocated.json"
        database.write_text(json.dumps(rows), encoding="utf8")
        digest = sha(database.read_bytes())
        verify = json.loads(self.run(self.source, self.args.cx, "migrate", "verify", self.out,
                                     "--allow-build", "--reference-commands", database,
                                     "-j", "1", "--json", expected=0 if name == "sv" else 1))
        evidence = verify["profiles"]["Debug"]["referenceCommands"]
        self.check(sha(exported.read_bytes()) == exported_digest and
                   evidence["databaseSha256"] == digest == sha(database.read_bytes()) and
                   not evidence["executed"] and
                   evidence["candidateUnits"] == evidence["referenceRecords"] == len(original_units),
                   "Xmake database covers each compilation without execution", evidence)
        if name == "sv":
            self.check(verify["referenceCommandsPassed"] and not verify["canStage"] and
                       evidence["matched"] == len(original_units),
                       "explicit C99 compilation matches, tests require separate approval", evidence)
        else:
            self.check(not verify["referenceCommandsPassed"] and not verify["canStage"] and
                       evidence["status"] == "incomplete" and
                       evidence["uncovered"] == len(original_units) and
                       {row.get("reason") for row in evidence["items"]} == {"implicit-standard"},
                       "compiler default dialect remains uncovered", evidence)
        self.report["referenceCommands"] = {key: evidence[key] for key in
                                            ("status", "referenceRecords", "matched",
                                             "differences", "uncovered", "executed")}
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
                self.check(order == reified["linkOrder"] == build["linkDetails"][target]["orderedLibraries"]
                           == ["sv"], f"{target} local library order")
                self.check(reified["tests"][0]["origin"]["file"] == "test/xmake.lua",
                           f"{target} task location")
                self.output(lib.parent / target, Path(build["outputs"][target]), target)
            return

        self.check(not any(s.endswith("/lz4file.c") for s in original_units),
                   "Xmake file exclusion")
        self.lz4_client(lib, migrated_lib, "lz4/lib")

    def lz4_client(self, lib, migrated_lib, include):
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
        name = "roundtrip.exe" if sys.platform == "win32" else "roundtrip"
        for directory, archive in [(self.original, lib), (self.out, migrated_lib)]:
            self.run(directory, self.args.cxc or "cxc", "-x", "c", "-std=c99", "-I" + include,
                     src, "-x", "none", archive, "-o", name)
        self.output(self.original / name, self.out / name, "archive roundtrip")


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
        self.report["reference"] = "ninja " + clean(self.run(original, "ninja", "--version")).strip()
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
                   build["linkDetails"]["ninja"]["orderedLibraries"] == [core],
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


    def cmake_lz4(self):
        """A nested top-level CMake entry and two distinct uses of five C files."""
        original = self.original
        compiled = self.root / "build"
        win = sys.platform == "win32"
        entry = "build/cmake/CMakeLists.txt"
        for key in ("CC", "CXX", "AR", "CFLAGS", "CXXFLAGS", "LDFLAGS", "CMAKE_GENERATOR",
                    "CMAKE_TOOLCHAIN_FILE", "CMAKE_PREFIX_PATH", "CMAKE_PROJECT_INCLUDE",
                    "CMAKE_PROJECT_TOP_LEVEL_INCLUDES"):
            self.env.pop(key, None)
        self.env.update(CMAKE_BUILD_PARALLEL_LEVEL="1")
        gcc = shutil.which("gcc", path=self.env["PATH"])
        require(gcc, "A GNU C compiler is required for the reference build")
        settings = ["-DLZ4_BUNDLED_MODE=ON", "-DCMAKE_C_STANDARD=11", "-DCMAKE_C_EXTENSIONS=ON",
                    "-DCMAKE_C_STANDARD_REQUIRED=ON", "-DCMAKE_INSTALL_LIBDIR=lib",
                    "-DCMAKE_INSTALL_PREFIX=" + ("C:/cx-lz4" if win else "/usr/local")]
        self.report["reference"] = clean(self.run(original, "cmake", "--version")).splitlines()[0]
        self.report["referenceGCC"] = clean(
            self.run(original, gcc, "-dumpfullversion", "-dumpversion")).strip()
        self.run(original, "cmake", "-G", "Ninja", "-S", (original / entry).parent, "-B", compiled,
                 "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON",
                 "-DCMAKE_C_COMPILER=" + Path(gcc).as_posix(), *settings)
        self.run(original, "cmake", "--build", compiled, "--parallel", "1")
        observed = {}
        for line in (compiled / "CMakeCache.txt").read_text(encoding="utf8").splitlines():
            probe = re.fullmatch(r"(CFLAG_[A-Za-z_]+):INTERNAL=(.*)", line)
            if probe:
                require(probe[2] in {"", "0", "1"}, ("unexpected probe result", line))
                observed[probe[1]] = "ON" if probe[2] == "1" else "OFF"
        self.check(len(observed) == 11, "explicit LZ4 compiler probe answers", observed)
        self.report["probeAnswers"] = observed
        settings.extend("-D" + key + "=" + value for key, value in sorted(observed.items()))
        args = ["--config", "Release", "--file", entry, *settings]
        info = self.migrate("cmake", *args)
        self.check(info["entry"] == entry and info["project"] == "LZ4" and
                   info["version"] == "1.10.0" and "lib/lz4.h" in info["inputs"],
                   "version parsed from the library header above the CMake entry directory")
        targets = self.prepare("cmake", *args)
        expected = {"lz4_static", "lz4cli"}
        self.check(set(targets) == expected and not targets["lz4cli"]["linkOrder"],
                   "separate static library and self-contained CLI", sorted(targets))
        self.report["targets"] = sorted(expected)
        left = (compiled / "liblz4.pc").read_bytes()
        right = (self.out / "cx-generated/liblz4.pc").read_bytes()
        self.check(left == right, "liblz4.pc exact bytes", (left[-310:], right[-310:]))
        self.report["pkgConfig"] = {"liblz4.pc": sha(left)}
        build = self.build(release=True)
        outputs = build["outputs"]
        self.check(set(outputs) == expected, "native build target identities", list(outputs))
        by_target = {}
        for entry in json.loads((compiled / "compile_commands.json").read_bytes()):
            file = Path(entry["file"]).resolve(strict=True).relative_to(original).as_posix()
            output = Path(entry["output"]).as_posix()
            identity = re.search(r"(?:^|/)CMakeFiles/(lz4cli|lz4_static)\.dir/", output)
            require(identity, ("missing target in CMake output", output))
            command = entry["command"].replace("\\", "/") if win else entry["command"]
            tokens = shlex.split(command)
            for i, word in enumerate(tokens):
                if word.startswith("-I"):
                    # LZ4 computes its library path from build/cmake/../..
                    include = Path(word[2:]).resolve(strict=True)
                    tokens[i] = "-I" + include.relative_to(original).as_posix()
            key = (identity[1], file)
            require(key not in by_target, ("duplicate target/source pair", key))
            by_target[key] = tokens
        actual = {}
        for target, indexes in build["targets"].items():
            for i in indexes:
                unit = build["units"][i]
                file = Path(unit["source"]).relative_to(self.out).as_posix()
                require((target, file) not in actual, ("duplicate migrated pair", target, file))
                actual[(target, file)] = unit["arguments"]
        self.check(set(actual) == set(by_target) and len(actual) == 17,
                   "17 target and source pairs", sorted(set(actual) ^ set(by_target)))
        self.report["translationUnits"] = len(actual)
        self.report["sourceNames"] = sorted({file for _, file in actual})
        self.report["comparedOptions"] = ["-D", "-I", "-O", "-std=", "-fPIC", "-fPIE"]
        def selected(tokens):
            return sorted(token for token in tokens if token.startswith(tuple(self.report["comparedOptions"])))
        for pair, reference in by_target.items():
            require(selected(reference) == selected(actual[pair]),
                    (pair, "compiler settings differ", selected(reference), selected(actual[pair])))
        self.check(True, "per-target GNU C dialect, definitions, include paths and flags")
        repeated = [file for target, file in actual if target == "lz4_static"]
        self.check(len(repeated) == 5 and all(
            "-DXXH_NAMESPACE=LZ4_" in actual[("lz4_static", file)] and
            "-DXXH_NAMESPACE=LZ4_" not in actual[("lz4cli", file)]
            for file in repeated), "all five library files retain two distinct compilation contexts")
        self.report["repeatedSources"] = sorted(repeated)
        static = Path(outputs["lz4_static"])
        command = Path(outputs["lz4cli"])
        self.check(static.name == "liblz4.a" and command.name == ("lz4.exe" if win else "lz4"),
                   "output names")
        baseline = compiled / command.name
        clear = b"oak/elm/ash/willow\n" * 857 + bytes(range(256)) * 41
        for level in (1, 9):
            packed = self.output(baseline, command, f"compress q{level}", "-q", "-T1", "-z",
                                 "-c", f"-{level}", stdin=clear)
            unpacked = self.output(baseline, command, f"decompress q{level}", "-q", "-d",
                                   "-c", stdin=packed)
            self.check(unpacked == clear and len(packed) < len(clear), f"round trip q{level}")
        self.lz4_client(compiled / static.name, static, "lib")

    def brotli(self):
        original = self.original
        compiled = self.root / "build"
        win = sys.platform == "win32"
        for key in ("CC", "CXX", "AR", "CFLAGS", "CXXFLAGS", "LDFLAGS", "CMAKE_GENERATOR",
                    "CMAKE_TOOLCHAIN_FILE", "CMAKE_PREFIX_PATH", "CMAKE_PROJECT_INCLUDE"):
            self.env.pop(key, None)
        self.env.pop("DESTDIR", None)
        self.env.pop("CMAKE_INSTALL_MODE", None)
        self.env.update(CMAKE_BUILD_PARALLEL_LEVEL="1")
        settings = ["-DBUILD_SHARED_LIBS=OFF", "-DBROTLI_DISABLE_TESTS=ON",
                    "-DCMAKE_INSTALL_PREFIX=" + ("C:/cx-brotli" if win else "/usr/local"),
                    "-DCMAKE_INSTALL_LIBDIR=lib"]
        gcc = shutil.which("gcc", path=self.env["PATH"])
        require(gcc, "A GNU C compiler is required for the reference build")
        self.report["reference"] = clean(self.run(original, "cmake", "--version")).splitlines()[0]
        self.report["referenceGCC"] = clean(
            self.run(original, gcc, "-dumpfullversion", "-dumpversion")).strip()
        self.run(original, "cmake", "-G", "Ninja", "-S", original, "-B", compiled,
                 "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON",
                 "-DCMAKE_C_COMPILER=" + Path(gcc).as_posix(), *settings)
        self.run(original, "cmake", "--build", compiled, "--parallel", "1", "--target", "brotli")
        # The compiler probes belong solely to the upstream comparison. Supply
        # each observed answer explicitly, without passing a CMake cache to CX.
        observed = {}
        for line in (compiled / "CMakeCache.txt").read_text(encoding="utf8").splitlines():
            probe = re.fullmatch(r"(BROTLI_EMSCRIPTEN|LOG2_RES|LOG2_LIBM_RES):INTERNAL=(.*)", line)
            if probe:
                require(probe[2] in {"", "0", "1"}, ("unexpected probe result", line))
                observed[probe[1]] = "ON" if probe[2] == "1" else "OFF"
        self.check(observed.get("BROTLI_EMSCRIPTEN") == "OFF" and "LOG2_RES" in observed and
                   (observed["LOG2_RES"] == "ON" or "LOG2_LIBM_RES" in observed),
                   "explicit compiler probe answers", observed)
        self.report["probeAnswers"] = observed
        settings.extend("-D" + key + "=" + value for key, value in sorted(observed.items()))
        targets = self.prepare("cmake", "--config", "Release", *settings)
        expected = {"brotli", "brotlicommon", "brotlidec", "brotlienc"}
        self.check(set(targets) == expected, "three static libraries and one command-line tool",
                   sorted(targets))
        self.report["targets"] = sorted(expected)
        for name in sorted(expected - {"brotli"}):
            file = "lib" + name + ".pc"
            left = (compiled / file).read_bytes()
            right = (self.out / "cx-generated" / file).read_bytes()
            self.check(left == right, file + " exact bytes", (left[:120], right[:120]))
            self.report.setdefault("pkgConfig", {})[file] = sha(left)
        build = self.build(release=True)
        outputs = build["outputs"]
        self.check(set(outputs) == expected, "native build target identities", list(outputs))
        original_units = {}
        database = (compiled / "compile_commands.json").read_bytes()
        for entry in json.loads(database):
            filename = Path(entry["file"]).relative_to(original).as_posix()
            require(filename not in original_units, ("duplicate compile", filename))
            command = entry["command"].replace("\\", "/") if win else entry["command"]
            tokens = shlex.split(command)
            # Compare include search paths relative to the respective source tree.
            for i, word in enumerate(tokens):
                if word.startswith("-I"):
                    tokens[i] = "-I" + Path(word[2:]).relative_to(original).as_posix()
            original_units[filename] = tokens
        keys = ("-D", "-I", "-O", "-fPIC", "-fPIE")
        self.report["implicitDefaults"] = ["C dialect"]
        self.compare_units(build, original_units, keys)
        reference = clean(self.run(compiled, "ninja", "-t", "commands", "brotli")).splitlines()[-1]
        libraries = re.findall(r"\blib(brotli(?:enc|dec|common))\.a\b", reference)
        link = targets["brotli"]["config"]["native"].get("link", [])
        self.check(libraries == ["brotlienc", "brotlidec", "brotlicommon"] and
                   libraries == targets["brotli"]["linkOrder"] and
                   libraries == build["linkDetails"]["brotli"]["orderedLibraries"] and
                   link == re.findall(r"(?<!\S)-lm(?=\s|$)", reference),
                   "ordered archives and math library", (libraries, link))
        by_path = {Path(value): key for key, value in outputs.items()}
        actual_link = [by_path.get(Path(arg), arg) for arg in build["links"]["brotli"]
                       if Path(arg) in by_path or arg == "-lm"]
        self.check(actual_link == libraries + link and
                   all(not build["linkDetails"][lib]["orderedLibraries"] for lib in libraries),
                   "linker arguments match, archiver has no library operands", actual_link)
        self.report["linkOrder"] = actual_link
        for key, output in outputs.items():
            self.check((compiled / Path(output).name).is_file(), key + " output name")
        left = compiled / ("brotli.exe" if win else "brotli")
        right = Path(outputs["brotli"])
        self.check(b"1.1.0" in self.output(left, right, "version", "--version"), "release version")
        clear = b"red / orange / blue\n" * 160 + bytes(range(256)) * 9
        for level in (1, 6, 11):
            quality = f"-{level}" if level < 11 else "-Z"
            encoded = self.output(left, right, f"compress q{level}", "-c", quality, stdin=clear)
            decoded = self.output(left, right, f"decompress q{level}", "-d", "-c", stdin=encoded)
            self.check(decoded == clear and 0 < len(encoded) < len(clear),
                       f"binary round trip at quality {level}")

        # Install only the reviewed upstream CMake project, under the temporary
        # test root. Do not assume that the CX output implements installation.
        installed = self.root / "reference-install"
        self.run(original, "cmake", "--install", compiled, "--prefix", installed)
        public = inventory(installed / "include" / "brotli")
        self.check(public == inventory(self.out / "c/include/brotli") and
                   {"encode.h", "decode.h"} <= public.keys(), "installed public header bytes")
        for file, expected_digest in self.report["pkgConfig"].items():
            self.check(sha((installed / "lib" / "pkgconfig" / file).read_bytes()) == expected_digest,
                       file + " installed metadata")
        # Stage the CX outputs independently. Compare the actual files to the
        # upstream manifest without relying on binary equivalence across compilers.
        staged = self.root / "candidate-install"
        shutil.copytree(self.out / "c/include/brotli", staged / "include/brotli")
        (staged / "bin").mkdir()
        (staged / "lib/pkgconfig").mkdir(parents=True)
        for key, output in outputs.items():
            shutil.copy2(output, staged / ("bin" if key == "brotli" else "lib") / Path(output).name)
        for file in self.report["pkgConfig"]:
            shutil.copy2(self.out / "cx-generated" / file, staged / "lib/pkgconfig" / file)
        proof = json.loads(self.run(self.source, self.args.cx, "migrate", "verify", self.out,
                                    "--allow-build", "-j", "1", "--json"))
        self.check(proof["profiles"]["Release"]["build"] == "pass", "verify migrated products")
        expected_files, actual_files = inventory(installed), inventory(staged)
        self.check(set(expected_files) == set(actual_files), "staged paths match upstream install")
        different = sorted(key for key in expected_files if actual_files[key] != expected_files[key])
        compare = ("migrate", "install-check", self.out, "--reference-prefix", installed,
                   "--candidate-prefix", staged, "--reference-manifest",
                   compiled / "install_manifest.txt", "--json")
        checked = json.loads(self.run(self.source, self.args.cx, *compare,
                                      static=True, expected=int(bool(different))))
        observed = {item["path"]: item for item in checked["files"]}
        self.check(set(observed) == set(expected_files)
                   and checked["status"] == ("different" if different else "match")
                   and checked["counts"]["manifestIssues"] == 0
                   and not checked["omitted"] and not checked["executed"]
                   and not checked["abiVerified"] and not checked["installationVerified"]
                   and all(row["reference"]["sha256"] == expected_files[key] and
                           row["candidate"]["sha256"] == actual_files[key] and
                           row["status"] == ("changed" if key in different else "identical")
                           for key, row in observed.items()),
                   "read-only install inventory and independent digest comparison", checked["counts"])
        self.check(checked["categories"]["header"] == {"identical": len(public)}
                   and checked["categories"]["pkg-config"] == {"identical": 3}
                   and {p["package"] for p in checked["products"]["outputs"]
                        if p["status"] == "same-bytes" and p["installHint"]} == expected,
                   "public headers, package metadata and verified candidate products",
                   checked["products"])
        self.report["installComparison"] = {"counts": checked["counts"],
                                             "categories": checked["categories"],
                                             "differentBytes": different}
        removed = staged / "lib/pkgconfig/libbrotlienc.pc"
        backup = removed.read_bytes()
        removed.unlink()
        gap = json.loads(self.run(self.source, self.args.cx, *compare, static=True, expected=1))
        self.check([item["path"] for item in gap["files"] if item["status"] == "missing"]
                   == ["lib/pkgconfig/libbrotlienc.pc"], "diagnoses a missing package description")
        removed.write_bytes(backup)
        self.check(inventory(installed) == expected_files and inventory(staged) == actual_files,
                   "staged inventories unchanged after comparison")
        # Compile an independent, public-API-only program with the same GNU
        # driver against the two header sets and the two groups of archives.
        source = self.root / "independent.c"
        source.write_text(r"""#include <brotli/encode.h>
#include <brotli/decode.h>
#include <stdio.h>
#include <string.h>
int main(void) {
    const unsigned char input[] = "stone/sand/stone/sand/stone/sand/stone/sand";
    unsigned char encoded[256], output[sizeof input];
    size_t size = sizeof encoded, length = sizeof output;
    if (!BrotliEncoderCompress(5, BROTLI_DEFAULT_WINDOW, BROTLI_MODE_TEXT,
                               sizeof input, input, &size, encoded)) return 1;
    if (BrotliDecoderDecompress(size, encoded, &length, output) != BROTLI_DECODER_RESULT_SUCCESS ||
        length != sizeof input || memcmp(input, output, length)) return 2;
    printf("%u %u %u %s\n", (unsigned)BrotliEncoderVersion(), (unsigned)BrotliDecoderVersion(),
           (unsigned)size, (const char *)output);
    return 0;
}
""", encoding="utf8")
        programs = []
        for location, include, archives in [
            (installed, installed / "include",
             [installed / "lib" / Path(outputs[key]).name for key in libraries]),
            (staged, staged / "include",
             [staged / "lib" / Path(outputs[key]).name for key in libraries]),
        ]:
            client = location / ("consumer.exe" if win else "consumer")
            self.run(location, gcc, "-std=c11", "-I" + str(include), source, *archives, *link,
                     "-o", client)
            programs.append(client)
        self.output(*programs, "independent C consumer")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--list", action="store_true", help="print expected archives without running anything")
    parser.add_argument("--cx", type=Path)
    parser.add_argument("--cxc", type=Path)
    parser.add_argument("--xmake", type=Path)
    parser.add_argument("--archives", type=Path)
    parser.add_argument("--work", type=Path)
    parser.add_argument("--case", choices=("sv", "lz4", "ninja", "brotli", "lz4-cmake"), action="append")
    parser.add_argument("--out", type=Path)
    args = parser.parse_args()
    if args.list:
        print(json.dumps({name: pin(name) for name in PINS}, indent=2))
        return
    cmake_cases = ["brotli", "lz4-cmake"]
    cases = args.case or (cmake_cases if sys.platform == "win32" else
                          ["sv", "lz4", "ninja", *cmake_cases])
    if not (sys.platform.startswith("linux") or
            sys.platform == "win32" and set(cases) <= set(cmake_cases)):
        parser.error("use Linux for all projects or Windows for brotli and lz4-cmake")
    if not args.cx or not args.archives or not args.work:
        parser.error("provide --cx, --archives and --work to run reference builds")
    args.work.mkdir(parents=True, exist_ok=True)
    args.cx = args.cx.resolve(strict=True)
    if args.cxc:
        args.cxc = args.cxc.resolve(strict=True)
    if args.xmake:
        args.xmake = args.xmake.resolve(strict=True)
    summary = {"format": "cx-migration-projects/1", "platform": sys.platform,
               "cxSha256": sha(args.cx.read_bytes()), "results": []}
    if args.cxc:
        summary["cxcSha256"] = sha(args.cxc.read_bytes())
    for name in cases:
        with tempfile.TemporaryDirectory(dir=args.work, prefix="reference " + name + " ") as tmp:
            trial = Trial(args, Path(tmp).resolve(), name)
            if name == "ninja":
                trial.ninja()
            elif name == "brotli":
                trial.brotli()
            elif name == "lz4-cmake":
                trial.cmake_lz4()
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
