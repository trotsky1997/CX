#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Locked source checks, offline transfer, exact Git and upstream recovery."""
import argparse
import hashlib
import io
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import zipfile


def check(condition, detail):
    if not condition:
        raise RuntimeError(str(detail))


def digest(file):
    return hashlib.sha256(file.read_bytes()).hexdigest()


def contents(root):
    return sorted((p.relative_to(root).as_posix(), digest(p) if p.is_file() else None)
                  for p in root.rglob("*") if not p.is_symlink())


def git(root, *args):
    result = subprocess.run(
        ["git", "-c", "user.name=CX test", "-c", "user.email=cx@example.invalid",
         "-c", "core.autocrlf=false", "-c", "commit.gpgSign=false", "-c",
         "core.hooksPath=disabled", *args], capture_output=True, cwd=root, timeout=60)
    check(result.returncode == 0, result.stderr[-450:])
    return result.stdout.decode().strip()


def commit(root):
    check(Path(git(root, "rev-parse", "--show-toplevel")).samefile(root), "fixture Git root")
    git(root, "add", "--all")
    git(root, "commit", "--quiet", "-m", "Fixture release")
    git(root, "tag", "v1.2.0")
    return git(root, "rev-parse", "HEAD")


def library(root, name, number, folder="."):
    place = root / folder
    (place / "src").mkdir(parents=True)
    (place / "cx.toml").write_text(f'[package]\nname="{name}"\nversion="1.2.0"\n'
                                   f'exports=["{name}"]\n')
    (place / "src/lib.cppm").write_text(f'export module {name};\n'
                                        f'export int {name}_value(){{return {number};}}\n')
    git(root, "init", "--quiet", "--initial-branch=main", "--template=")
    return commit(root)


def project(root, source, extra=""):
    (root / "src").mkdir(parents=True)
    (root / "cx.toml").write_text('[package]\nname="client"\nversion="1.0.0"\n' + extra)
    (root / "src/main.cpp").write_text(source)
    return root


def fresh(original, dest):
    return shutil.copytree(original, dest, ignore=shutil.ignore_patterns(".cx"))


class Fixture:
    def __init__(self, cx, schema):
        self.cx = cx
        self.calls = 0
        self.responses = []
        self.validator = None
        if schema:
            from jsonschema import Draft202012Validator
            path = Path(__file__).resolve().parents[1] / "schema/automation.schema.json"
            document = json.loads(path.read_bytes())
            Draft202012Validator.check_schema(document)
            self.validator = Draft202012Validator(document)

    def call(self, cwd, *args, error="", blocked=False, text=False, index=None):
        cmd = [self.cx, *map(str, args)]
        if not text:
            cmd.append("--json")
        env = dict(os.environ, NO_COLOR="1", HTTPS_PROXY="http://127.0.0.1:1",
                   https_proxy="http://127.0.0.1:1", ALL_PROXY="http://127.0.0.1:1",
                   NO_PROXY="", no_proxy="")
        checking = ((args[0] == "fetch" and ("--all-locked" in args or "--check" in args))
                    or (args[0] == "lock" and "--prune-stale" in args))
        if index:
            env["CX_INDEX"] = str(index)
            env["CX_SOURCE_ROOT"] = str(index / "sources")
        if checking:
            env.update(CX_CXC=str(cwd / "missing-cxc"), GIT_TRACE=str(cwd / "forbidden-git.log"))
        result = subprocess.run(cmd, cwd=cwd, capture_output=True, env=env, timeout=300)
        self.calls += 1
        check(result.returncode == (1 if error or blocked else 0),
              (cmd, result.returncode, result.stderr[-650:], result.stdout[-1600:]))
        if checking:
            check(not (cwd / "forbidden-git.log").exists(), "unexpected Git process")
        if text:
            return result.stdout.decode()
        data = json.loads(result.stdout)
        if checking:
            self.responses.append(data)
        if self.validator and checking:
            failure = next(self.validator.iter_errors(data), None)
            check(not failure, failure.message[:700] if failure else "")
        if error:
            check(data["error"]["code"] == error, data)
        if blocked:
            check(data["status"] == "blocked" and not data["ok"], data)
        if checking and not error:
            check(data["offline"] and not data["compilerChecked"], data)
        return data

    def run(self, app):
        lock = (app / "cx.lock").read_bytes()
        data = self.call(app, "run", "--offline", "--locked", "-j", "1")
        check(data["stdout"].strip() == "42", data)
        check((app / "cx.lock").read_bytes() == lock, "a locked run changed the lockfile")


def git_sources(s, root):
    app = project(root / "app", 'import abc;\nimport other;\n#include <cstdio>\n'
                  'int main(){std::printf("%d\\n",abc_value()+other_value());}\n')
    team = root / "team"
    lib = library(root / "abc-repo", "abc", 40)
    second = library(root / "direct", "other", 2, "modules/other")
    s.call(app, "registry", "manage", "init", team, "--name", "team")
    s.call(app, "registry", "manage", "link", root / "abc-repo", "--ref", "v1.2.0",
           "--index-dir", team, "--owner", "test", "--offline")
    index = commit(team)
    s.call(app, "registry", "manage", "add", "team", "../team", "--ref", "main")
    s.call(app, "add", "team:abc@1.2.0", "--offline")
    s.call(app, "add", "../direct", "--path", "modules/other", "--ref", "v1.2.0", "--offline")
    lock = (app / "cx.lock").read_bytes()
    before = contents(app)
    result = s.call(app, "pkg", "fetch", "--check", "--locked", "--offline")
    check(result["counts"]["verified"] == 2 and contents(app) == before, result)
    rows = {item["id"]: item for item in result["sources"]}
    check(rows["team:abc"]["sourceCommit"] == lib and rows["team:abc"]["indexCommit"] == index
          and rows["git:other"]["sourceCommit"] == second, rows)
    check(str(root) not in json.dumps(result), "source check leaked local Git paths")
    legacy = root / "legacy"
    s.call(app, "pkg", "fetch", "--locked", "--offline", "--out", legacy)
    s.call(app, "pkg", "fetch", "--check", "--from", legacy, "--sha256", digest(legacy / "bundle.json"))
    s.call(app, "pkg", "fetch", "--check", "--out", root / "forbidden", error="arguments")
    s.call(app, "pkg", "fetch", "--all-locked", "--dev", error="arguments")
    for directory in (team, root / "abc-repo", root / "direct"):
        directory.rename(directory.with_name("offline-" + directory.name))
    (app / ".cx/store").rename(root / "old-store")
    # The exact linked Git source is still present. Drop the index snapshot.
    next((app / ".cx/registries").rglob(index + ".tar")).unlink()
    raw = next((app / ".cx/registries").rglob(lib + ".tar"))
    original = raw.read_bytes()
    raw.write_bytes(original + b"bad")
    before = contents(app)
    bad = s.call(app, "pkg", "fetch", "--all-locked", "--offline", blocked=True)
    check(bad["counts"]["damaged"] == 1 and before == contents(app), bad)
    raw.write_bytes(original)
    before = contents(app)
    missing = s.call(app, "pkg", "fetch", "--all-locked", "--check", blocked=True)
    check(missing["counts"]["missing"] == 2 and contents(app) == before and
          all(row["via"] == "git-archive" for row in missing["sources"]), missing)
    restored = s.call(app, "pkg", "fetch", "--all-locked", "--offline")
    check(restored["counts"]["restored"] == 2, restored)
    s.run(app)
    check((app / "cx.lock").read_bytes() == lock, "Git recovery modified cx.lock")
    kit = root / "git kit"
    exported = s.call(app, "pkg", "fetch", "--all-locked", "--out", kit)
    empty = fresh(app, root / "cold")
    before = contents(empty)
    checked = s.call(empty, "pkg", "fetch", "--all-locked", "--check", "--from", kit)
    check(checked["bundleSha256"] == exported["bundleSha256"] and contents(empty) == before,
          "bundle check wrote to project")
    s.call(empty, "pkg", "fetch", "--all-locked", "--from", kit, "--sha256", "a" * 64, error="integrity")
    check(before == contents(empty), "bad kit digest created files")
    s.call(empty, "pkg", "fetch", "--all-locked", "--from", kit, "--sha256", checked["bundleSha256"])
    repeat = s.call(empty, "pkg", "fetch", "--all-locked", "--from", kit)
    check(not repeat["counts"]["restored"], repeat)
    s.run(empty)

def mirror_package(mirror, name, text, deps=()):
    data = io.BytesIO()
    with zipfile.ZipFile(data, "w") as archive:
        archive.writestr(f"{name}/include/{name}.hpp", text)
    raw = data.getvalue()
    sha = hashlib.sha256(raw).hexdigest()
    (mirror / "archives").mkdir(parents=True, exist_ok=True)
    (mirror / "archives" / sha).write_bytes(raw)
    return {"name": name, "tap": "homebrew/core", "desc": name,
            "versions": {"stable": "1.2.3"}, "dependencies": list(deps),
            "urls": {"stable": {"url": "https://example.invalid/" + name + ".zip",
                                "checksum": sha}},
            "ruby_source_checksum": {"sha256": "a" * 64}}


def archive_sources(s, root):
    mirror = root / "mirror"
    source = ('#include <calc.hpp>\n#include <cstdio>\n'
              'int main(){std::printf("%d\\n",calculate());}\n')
    app = project(root / "app", source, '[features]\nfast=false\ndev=false\n')
    normal = mirror_package(mirror, "numbers", "inline int base(){return 40;}\n")
    helper = mirror_package(mirror, "testhelper", "inline int verify(){return 1;}\n")
    calc = mirror_package(mirror, "calc", '#include "numbers.hpp"\n'
                          'inline int calculate(){return base()+2;}\n', ["numbers"])
    catalog = mirror / "formula.json"
    catalog.write_text(json.dumps([normal, helper, calc]))
    offline = ["--index-dir", mirror, "--offline"]
    s.call(app, "add", "linuxbrew:calc@1.2.3", *offline)
    s.call(app, "add", "brew:testhelper@1.2.3", "--dev", *offline)
    s.call(app, "lock", "--dev", *offline)
    s.call(app, "lock", "--feature", "fast", *offline)
    s.call(app, "lock", "--feature", "dev", *offline)
    s.run(app)
    # Generate another real selection in a separate checkout. Here the same
    # id and the same version select different archive and tree digests.
    other = project(root / "other", source, '[features]\nfast=false\ndev=false\n')
    alternate = mirror_package(mirror, "calc", '#include "numbers.hpp"\n'
                               'inline int calculate(){return base()+3;}\n', ["numbers"])
    catalog.write_text(json.dumps([normal, helper, alternate]))
    target = "linux-arm64"
    s.call(other, "add", "linuxbrew:calc@1.2.3", "--target", target, *offline)
    path = app / "cx.lock"
    doc = json.loads(path.read_bytes())
    foreign = json.loads((other / "cx.lock").read_bytes())
    doc["requests"].update(foreign["requests"])
    path.write_text(json.dumps(doc, indent=2) + "\n")
    lock = path.read_bytes()
    missing = s.call(app, "pkg", "fetch", "--all-locked", "--check", blocked=True)
    check(missing["counts"]["missing"] == 1 and missing["counts"]["distinct"] == 4, missing)
    check(len({r["sourceSha256"] for r in missing["sources"]
               if r["id"] == "homebrew:calc"}) == 2, "target-specific trees collapsed")
    selection = s.call(app, "pkg", "fetch", "--check", "--target", target, blocked=True)
    check(selection["counts"]["requests"] == 1 and
          selection["requests"][0]["target"] == target, selection)
    s.call(app, "pkg", "fetch", "--check", "--feature", "fast")
    s.call(app, "pkg", "fetch", "--check", "--feature", "dev")
    dev = s.call(app, "pkg", "fetch", "--check", "--dev")
    check(dev["counts"]["distinct"] == 3 and dev["requests"][0]["request"].endswith("/dev"), dev)
    before = contents(app)
    kit = root / "transfer"
    s.call(app, "pkg", "fetch", "--all-locked", "--out", kit, blocked=True)
    check(not kit.exists() and contents(app) == before, "failed export left data")
    catalog.unlink()
    # Recover from exact content after all revision metadata is gone.
    (app / ".cx/store").rename(root / "removed")
    before = contents(app)
    raw = mirror / "archives" / helper["urls"]["stable"]["checksum"]
    original = raw.read_bytes()
    raw.write_bytes(original + b"not permitted")
    broken = s.call(app, "pkg", "fetch", "--all-locked", *offline, blocked=True)
    check(broken["counts"]["damaged"] == 1 and before == contents(app), broken)
    raw.write_bytes(original)
    ok = s.call(app, "pkg", "fetch", "--all-locked", *offline)
    check(ok["counts"]["restored"] == 4, ok)
    s.run(app)
    output = s.call(app, "pkg", "fetch", "--all-locked", "--out", kit)
    check((kit / "cx.lock").read_bytes() == lock and len(list((kit / "store").iterdir())) == 4
          and output["counts"]["packages"] > output["counts"]["distinct"], output)
    check(output["bundleSha256"] == digest(kit / "bundle.json"), "wrong manifest fingerprint")
    cold = fresh(app, root / "cold")
    files = sorted(kit.glob("store/*/src/include/*.hpp"))
    old = files[-1].read_bytes()
    files[-1].write_bytes(old + b"broken")
    before = contents(cold)
    bad = s.call(cold, "pkg", "fetch", "--all-locked", "--from", kit, blocked=True)
    check(bad["counts"]["damaged"] == 1 and contents(cold) == before, bad)
    files[-1].write_bytes(old)
    links = True
    marker = root / "probe-link"
    try:
        marker.symlink_to(files[0])
        marker.unlink()
    except OSError as exc:
        if os.name != "nt" or getattr(exc, "winerror", 0) != 1314:
            raise
        links = False
    if links:
        # Identical bytes through a symlink are still outside the bundle.
        saved = root / "outside.hpp"
        files[0].rename(saved)
        files[0].symlink_to(saved)
        s.call(cold, "pkg", "fetch", "--all-locked", "--from", kit, blocked=True)
        check(contents(cold) == before, "symlink was followed")
        files[0].unlink()
        saved.rename(files[0])
        link = root / "kit-link"
        link.symlink_to(kit, target_is_directory=True)
        s.call(cold, "pkg", "fetch", "--all-locked", "--check", "--from", link, error="path")
        link.unlink()
    carrier = kit / "bundle.json"
    meta = carrier.read_bytes()
    manifest = json.loads(meta)
    manifest["sources"]["extra"] = {}
    carrier.write_text(json.dumps(manifest))
    s.call(cold, "pkg", "fetch", "--all-locked", "--from", kit, error="bundle")
    carrier.write_bytes(meta)
    check(contents(cold) == before, "source table mismatch created files")
    restored = s.call(cold, "pkg", "fetch", "--all-locked", "--from", kit, "--sha256", digest(carrier))
    check(restored["counts"]["restored"] == 4, restored)
    s.call(cold, "pkg", "fetch", "--all-locked", "--check")
    s.run(cold)
    # Never overwrite a damaged cache or partly install siblings.
    store = cold / ".cx/store"
    local = sorted(store.glob("*/src/include/*.hpp"))
    local[0].write_bytes(b"changed")
    local[-1].parents[2].rename(root / "missing-tree")
    before = contents(cold)
    damaged = s.call(cold, "pkg", "fetch", "--all-locked", "--check", blocked=True)
    check(damaged["counts"]["missing"] == 1 and damaged["counts"]["damaged"] == 1, damaged)
    s.call(cold, "pkg", "fetch", "--all-locked", "--from", kit, blocked=True)
    check(before == contents(cold), "damaged local input allowed a partial restore")
    local[0].parents[2].rename(root / "damaged-tree")
    if links:
        cache_link = store / local[-1].parents[2].name
        cache_link.symlink_to(root / "missing-tree", target_is_directory=True)
        s.call(cold, "pkg", "fetch", "--all-locked", "--from", kit, blocked=True)
        check(cache_link.is_symlink(), "receiver followed a linked destination")
        cache_link.unlink()
    repaired = s.call(cold, "pkg", "fetch", "--all-locked", "--from", kit)
    check(repaired["counts"]["restored"] == 2 and (cold / "cx.lock").read_bytes() == lock, repaired)
    edited = cold / "cx.toml"
    edited.write_text(edited.read_text().replace("1.0.0", "1.0.1"))
    stale = s.call(cold, "pkg", "fetch", "--check", blocked=True)
    check(any(d["field"] == "version" for d in stale["differences"]), stale)
    # A malformed digest must never be interpreted as a store path.
    request = next(iter(doc["requests"].values()))
    request["packages"]["homebrew:calc"]["registry"]["release"]["source"]["sha256"] = "../bad"
    path.write_text(json.dumps(doc))
    before = contents(app)
    s.call(app, "pkg", "fetch", "--all-locked", "--check", error="integrity")
    check(contents(app) == before, "read-only check rewrote a malformed lock")

def git_mirror(s, root):
    mirror = root / "mirror"
    package = mirror_package(mirror, "value", "inline int result(){return 42;}\n")
    formulas = mirror / "Formula"
    formulas.mkdir()
    marker = root / "unexpected"
    (formulas / "value.rb").write_text(
        'class Value < Formula\n  desc "Offline value"\n'
        '  url "https://example.invalid/value-v1.2.3.zip"\n'
        f'  sha256 "{package["urls"]["stable"]["checksum"]}"\n'
        f'  def install\n    File.write("{marker.as_posix()}", "unsafe")\n  end\nend\n')
    git(mirror, "init", "--quiet", "--initial-branch=main", "--template=")
    revision = commit(mirror)
    app = project(root / "app", '#include <value.hpp>\n#include <cstdio>\n'
                  'int main(){std::printf("%d\\n",result());}\n')
    s.call(app, "registry", "manage", "add", "tap", "../mirror", "--offline")
    s.call(app, "add", "tap:value@1.2.3", "--offline")
    mirror.rename(root / "gone")
    (app / ".cx/store").rename(root / "old")
    result = s.call(app, "pkg", "fetch", "--all-locked", "--offline")
    row = result["sources"][0]
    check(row["indexCommit"] == revision and row["via"] == "git-archive", result)
    s.run(app)
    check(not marker.exists(), "executed a formula")
    manifest = app / "cx.toml"
    manifest.write_text(manifest.read_text().replace("../mirror", "../changed"))
    result = s.call(app, "pkg", "fetch", "--check", "--all-locked", blocked=True)
    check(any(d["field"] == "registries.tap" for d in result["differences"]), result)


def native(s, root):
    # A checked-out source is already a valid backup. Never let the export
    # stage become a descendant of the bytes it is about to copy.
    index = Path(__file__).resolve().parents[1] / "cx-index"
    mirror = root / "copy"
    shutil.copytree(index / "sources/fmt", mirror / "sources/fmt")
    app = project(root / "app", "int main(){}\n")
    version = json.loads((index / "index.json").read_bytes())["packages"]["fmt"]["versions"][-1]
    s.call(app, "add", "fmt@" + version["version"], "--offline", index=index)
    (app / ".cx/store").rename(root / "old")
    before = contents(mirror)
    nested = mirror / "sources/fmt/src/recurse"
    s.call(app, "pkg", "fetch", "--all-locked", "--index-dir", mirror, "--out", nested, error="bundle")
    check(before == contents(mirror), "export modified its own source")
    s.call(app, "pkg", "fetch", "--all-locked", "--index-dir", mirror, "--offline")
    s.call(app, "pkg", "fetch", "--check", "--locked")


def workspace(s, root):
    parent = root / "members"
    mirror = root / "mirror"
    shared = mirror_package(mirror, "shared", "inline int answer(){return 42;}\n")
    (mirror / "formula.json").write_text(json.dumps([shared]))
    for name in ("one", "two"):
        member = parent / name
        (member / "src").mkdir(parents=True)
        (member / "cx.toml").write_text(f'[package]\nname="{name}"\n[dependencies]\n'
                                         'shared="homebrew:shared@1.2.3"\n')
        (member / "src/main.cpp").write_text('#include <shared.hpp>\n'
                                               'int main(){return answer()!=42;}\n')
    (parent / "cx.toml").write_text('[workspace]\ndefault="one"\n[workspace.members]\n'
                                    'one="one"\ntwo="two"\n')
    s.call(parent, "lock", "--workspace", "--offline", "--index-dir", mirror)
    report = s.call(parent, "pkg", "fetch", "--all-locked", "--check")
    check(report["counts"]["distinct"] == 1 and report["counts"]["requests"] == 3 and
          report["counts"]["packages"] == 3, report)
    selected = s.call(parent, "pkg", "fetch", "--check", "--workspace")
    check(selected["requests"][0]["roots"] == ["one", "two"], selected)
    member = s.call(parent, "pkg", "fetch", "--check", "-p", "two")
    check(member["requests"][0]["roots"] == ["two"], member)
    text = s.call(parent, "pkg", "fetch", "--all-locked", "--check", text=True)
    check("1 verified" in text and "homebrew:shared@1.2.3" in text, text)

    # Removing the cache or registry must not turn old requests into
    # candidates. A missing member manifest must fail without pruning.
    cache = parent / ".cx"
    cache.rename(root / "kept-cache")
    mirror.rename(root / "temporarily-offline")
    lock = parent / "cx.lock"
    old = lock.read_bytes()
    all_requests = json.loads(old)["requests"]
    before = contents(parent)
    no_change = s.call(parent, "lock", "--prune-stale", "--offline")
    check(no_change["status"] == "unchanged" and not no_change["candidates"]
          and before == contents(parent), no_change)
    manifest = parent / "one/cx.toml"
    manifest.rename(parent / "one/cx.toml.saved")
    s.call(parent, "lock", "--prune-stale", error="manifest")
    check(not cache.exists() and lock.read_bytes() == old, "missing input changed the lock")
    (parent / "one/cx.toml.saved").rename(manifest)
    original = manifest.read_text()
    manifest.write_text(original.replace("[package]", '[package]\nversion="2.0.0"'))
    before = contents(parent)
    report = s.call(parent, "pkg", "fetch", "--check", "--all-locked", blocked=True)
    stale = sorted(key for key, req in all_requests.items() if "one" in req["roots"])
    retained = [key for key in all_requests if key not in stale]
    check(len(stale) == 2 and len(retained) == 1, all_requests)
    preview = s.call(parent, "lock", "--prune-stale", "--dry-run")
    check(preview["status"] == "preview" and not preview["applied"] and preview["dryRun"]
          and preview["lockSha256"] == preview["previousSha256"] == digest(lock)
          and preview["candidates"] == stale and preview["retained"] == retained
          and preview["differences"] == report["differences"], preview)
    text = s.call(parent, "lock", "--prune-stale", "--dry-run", text=True)
    check("one.version" in text and preview["planSha256"] in text, text)
    s.call(parent, "lock", "--prune-stale", "--locked", error="arguments")
    s.call(parent, "lock", "--prune-stale", "-p", "one", error="arguments")
    s.call(parent, "lock", "--prune-stale", "--plan-sha256", "0" * 64, error="stale")
    check(contents(parent) == before, "preview or invalid option wrote to disk")
    # Pin both the exact lock bytes and proposed declaration differences.
    apply = ("lock", "--prune-stale", "--plan-sha256", preview["planSha256"])
    lock.write_bytes(old + b"\n")
    s.call(parent, *apply, error="stale")
    check(lock.read_bytes() == old + b"\n", "overwrote a different lock")
    lock.write_bytes(old)
    other = parent / "two/cx.toml"
    saved = other.read_text()
    other.write_text(saved.replace("[package]", '[package]\nversion="1.1.0"'))
    s.call(parent, *apply, error="stale")
    protected = s.call(parent, "lock", "--prune-stale", blocked=True)
    check(not protected["retained"] and not protected["applied"] and
          lock.read_bytes() == old and not cache.exists(), protected)
    other.write_text(saved)
    if os.name == "posix":
        import fcntl
        cache.mkdir()
        with (cache / "build.lock").open("wb") as guard:
            fcntl.flock(guard, fcntl.LOCK_EX)
            s.call(parent, *apply, error="busy")
            check(lock.read_bytes() == old, "wrote through a held build lock")
    result = s.call(parent, *apply)
    expected = json.loads(old)
    for key in stale:
        del expected["requests"][key]
    check(result["applied"] and result["status"] == "pruned"
          and result["previousSha256"] == preview["lockSha256"]
          and result["lockSha256"] == digest(lock)
          and json.loads(lock.read_bytes()) == expected, result)
    check(not (cache / "store").exists(), "pruning installed dependencies")
    check(s.call(parent, "lock", "--prune-stale")["status"] == "unchanged", "not idempotent")
    (root / "kept-cache/store").rename(cache / "store")
    valid = s.call(parent, "pkg", "fetch", "--check", "--all-locked")
    check(valid["counts"]["requests"] == 1 and valid["counts"]["verified"] == 1, valid)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", type=Path, required=True)
    parser.add_argument("--tmp", type=Path, required=True)
    parser.add_argument("--out", type=Path)
    parser.add_argument("--validate", action="store_true")
    parser.add_argument("--responses", type=Path, help="capture raw JSON for schema validation")
    args = parser.parse_args()
    args.tmp.mkdir(parents=True, exist_ok=True)
    fixture = Fixture(args.cx.resolve(strict=True), args.validate)
    counts = {}
    with tempfile.TemporaryDirectory(dir=args.tmp, prefix="locked sources ") as folder:
        for group in (git_sources, archive_sources, workspace, git_mirror, native):
            first = fixture.calls
            group(fixture, Path(folder) / group.__name__)
            counts[group.__name__] = fixture.calls - first
            print(f"{group.__name__}: {counts[group.__name__]} commands", flush=True)
    report = {"format": "cx-locked-source-tests/1", "platform": os.name,
              "commands": fixture.calls, "groups": counts, "schemaValidation": args.validate}
    if args.responses:
        args.responses.write_text(json.dumps(fixture.responses), encoding="utf8")
    if args.out:
        args.out.write_text(json.dumps(report, indent=2) + "\n", encoding="utf8")
    print(f"Passed {fixture.calls} locked source commands on {os.name}")


if __name__ == "__main__":
    main()
