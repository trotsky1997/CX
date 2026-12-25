#!/usr/bin/env python3
"""Validate actual offline package records across every built-in registry and Git transport."""

import argparse
import base64
from copy import deepcopy
from hashlib import sha256, sha512
import io
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import zipfile

from jsonschema import Draft202012Validator

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from package_schema import standalone


def require(value, message):
    if not value:
        raise RuntimeError(str(message))


def put(path, value):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(value if isinstance(value, bytes) else value.encode("utf-8"))


def document(path, value):
    put(path, json.dumps(value))


def packed(files):
    stream = io.BytesIO()
    with zipfile.ZipFile(stream, "w") as archive:
        for name, content in files.items():
            archive.writestr(name, content)
    return stream.getvalue()


def fixtures(mirror):
    body = packed({"libabc/include/libabc.hpp": "inline int answer(){return 42;}\n"})
    digest = sha256(body).hexdigest()
    url = "https://example.invalid/libabc-1.2.3.zip"
    sri = "sha256-" + base64.b64encode(sha256(body).digest()).decode()
    document(mirror / "vcpkg/versions/baseline.json", {
        "default": {"libabc": {"baseline": "1.2.3", "port-version": 2}}})
    document(mirror / "vcpkg/versions/l-/libabc.json", {"versions": [
        {"version": "1.2.3", "port-version": 2, "git-tree": "a" * 40}]})
    document(mirror / "vcpkg/ports/libabc/vcpkg.json", {
        "name": "libabc", "version": "1.2.3", "port-version": 2,
        "dependencies": [{"name": "vcpkg-cmake", "host": True}]})
    put(mirror / "vcpkg/ports/libabc/portfile.cmake",
        'vcpkg_from_github(REPO example/libabc REF "v${VERSION}" SHA512 ' +
        sha512(body).hexdigest() + ')\n')
    document(mirror / "bcr/modules/libabc/metadata.json", {"versions": ["1.2.3"]})
    document(mirror / "bcr/modules/libabc/1.2.3/source.json", {
        "url": url, "integrity": sri, "strip_prefix": "libabc"})
    put(mirror / "bcr/modules/libabc/1.2.3/MODULE.bazel",
        'module(name="libabc", version="1.2.3")\nbazel_dep(name="rules_cc", version="0.1.2")\n')
    put(mirror / "xmake/packages/l/libabc/xmake.lua",
        'package("libabc")\nadd_urls("' + url + '")\nadd_versions("v1.2.3", "' +
        digest + '")\nadd_deps("cmake")\n')
    put(mirror / "conan/recipes/libabc/config.yml", 'versions:\n  "1.2.3": {folder: all}\n')
    put(mirror / "conan/recipes/libabc/all/conanfile.py",
        'from conan import ConanFile\nclass Libabc(ConanFile):\n'
        '    name = "libabc"\n    requires = "fmt/1.2.3"\n'
        '    test_requires = "catch2/3.0.0"\n')
    put(mirror / "conan/recipes/libabc/all/conandata.yml",
        'sources:\n  "1.2.3":\n    url: "' + url + '"\n    sha256: "' + digest + '"\n')
    document(mirror / "homebrew/formula.json", [{
        "name": "libabc", "versions": {"stable": "1.2.3"}, "revision": 2,
        "dependencies": ["fmt"], "build_dependencies": ["cmake"],
        "urls": {"stable": {"url": url, "checksum": digest}}}])
    for platform in ("win-64", "linux-64"):
        document(mirror / "conda-forge" / platform / "repodata.json", {
            "info": {"subdir": platform}, "packages": {}, "packages.conda": {
                "libabc-1.2.3-hcx_2.conda": {
                    "name": "libabc", "version": "1.2.3", "build": "hcx_2",
                    "build_number": 2, "sha256": digest,
                    "depends": ["fmt >=1,<2", "__win >=0"], "constrains": ["optional >=1"]}}})
    name = "Tools.Libabc"
    for version, kind in (("1.2.3", "portable"), ("1.0.0", "msi")):
        folder = mirror / "winget/manifests/t/Tools/Libabc" / version
        document(folder / (name + ".yaml"), {
            "PackageIdentifier": name, "PackageVersion": version, "DefaultLocale": "en-US"})
        document(folder / (name + ".installer.yaml"), {
            "PackageIdentifier": name, "PackageVersion": version, "InstallerType": kind,
            "Commands": ["libabc"], "Installers": [{"Architecture": "x64",
                "InstallerUrl": "https://example.invalid/libabc.exe",
                "InstallerSha256": digest, "Dependencies": {"PackageDependencies": [
                    {"PackageIdentifier": "Tools.Runtime", "MinimumVersion": "1.0"}]}}]})
    document(mirror / "scoop/bucket/libabc.json", {
        "version": "1.2.3", "url": "https://example.invalid/libabc.exe#/libabc.exe",
        "hash": digest, "bin": "libabc.exe", "depends": "base"})
    nuspec = ('<package><metadata><id>libabc</id><version>1.2.3</version>'
              '<dependencies><dependency id="base" version="[1,2)"/></dependencies>'
              '</metadata></package>')
    put(mirror / "choco/libabc.nuspec", nuspec)
    put(mirror / "choco/libabc.1.2.3.nupkg", packed({
        "libabc.nuspec": nuspec, "tools/include/libabc.hpp": "int answer();\n"}))


def main(args):
    exported = json.loads((ROOT / "schema/package.schema.json").read_bytes())
    automation = json.loads((ROOT / "schema/automation.schema.json").read_bytes())
    require(exported == standalone(automation), "standalone package schema has drifted")
    Draft202012Validator.check_schema(exported)
    validator = Draft202012Validator(exported)
    cx = args.cx.resolve(strict=True)
    args.tmp.mkdir(parents=True, exist_ok=True)
    calls, records = [], []
    env = {key: value for key, value in os.environ.items() if not key.startswith("CX_")}
    env.update(NO_COLOR="1", HTTPS_PROXY="http://127.0.0.1:1", https_proxy="http://127.0.0.1:1",
               ALL_PROXY="http://127.0.0.1:1", all_proxy="http://127.0.0.1:1", NO_PROXY="", no_proxy="")

    with tempfile.TemporaryDirectory(dir=args.tmp, prefix="CX registry contract ") as temp:
        root = Path(temp)
        project = root / "consumer"
        put(project / "cx.toml", '[package]\nname="consumer"\n')
        put(project / "src/main.cpp", 'int main(){return 0;}\n')
        env.update(CX_SDK_STORE=str(root / "sdk"), CX_TARGET_STORE=str(root / "targets"),
                   CX_MODULE_CACHE=str(root / "modules"))

        def call(*arguments, status=0, cwd=project):
            cmd = [str(cx), *map(str, arguments), "--json"]
            result = subprocess.run(cmd, cwd=cwd, env=env, capture_output=True, timeout=120)
            require(result.returncode == status,
                    (cmd, result.returncode, result.stdout[-1200:], result.stderr[-1200:]))
            data = json.loads(result.stdout)
            calls.append({"arguments": list(map(str, arguments)), "exitCode": result.returncode})
            return data

        def validate(record, context):
            error = next(validator.iter_errors(record), None)
            require(error is None, (context, error.json_path if error else "", str(error)))
            require(record["locator"] == record["registry"] + ":" + record["name"] +
                    ("@" + record["version"] if record["version"] else ""), context)
            records.append({"context": context, "package": record})
            return record

        def git(folder, *arguments):
            result = subprocess.run([
                "git", "-c", "core.hooksPath=disabled", "-c", "commit.gpgSign=false",
                "-c", "user.name=CX contract", "-c", "user.email=cx@example.invalid",
                "-c", "core.autocrlf=false", *arguments], cwd=folder,
                env=env, capture_output=True, timeout=45)
            require(result.returncode == 0, result.stderr)
            return result.stdout.decode().strip()

        library = root / "libabc"
        put(library / "cx.toml", '[package]\nname="libabc"\nversion="1.2.3"\nexports=["abc"]\n')
        put(library / "src/abc.cppm", 'export module abc;\nexport int answer(){return 42;}\n')
        git(library, "init", "-q", "-b", "main", "--template=")
        git(library, "add", ".")
        git(library, "commit", "-qm", "Publish fixture")
        source_commit = git(library, "rev-parse", "HEAD")
        mirror = root / "mirror"
        native = mirror / "cx-index"
        call("registry", "manage", "init", native, "--name", "team", "--offline")
        usage=(native / "README.md").read_text()
        for cmd in ("cx registry manage link", "cx registry manage check", "cx registry manage add", "cx registry index yank"):
            assert cmd in usage, cmd
        linked = call("registry", "manage", "link", library, "--ref", source_commit,
                      "--owner", "team", "--index-dir", native, "--offline")
        git(native, "add", ".")
        git(native, "commit", "-qm", "Index fixture")
        registry_commit = git(native, "rev-parse", "HEAD")
        fixtures(mirror)
        available = call("registry", "manage", "list")
        expected = {"cx-index", "vcpkg", "bcr", "xmake", "conan", "homebrew",
                    "conda-forge", "winget", "choco", "scoop"}
        require(set(available["builtin"]) == expected, available)
        details = {}
        for provider in sorted(expected):
            name = "Tools.Libabc" if provider == "winget" else "libabc"
            flags = ["--index-dir", mirror, "--offline", "--target", "windows-x64-gnu"]
            record = validate(call("pkg", "info", provider + ":" + name, *flags)["package"],
                              provider + ":info")
            require(record["provider"] == provider and record["provenance"]["transport"] == "snapshot",
                    record)
            details[provider] = record
            rows = call("pkg", "search", name, "--registry", provider, *flags)["packages"]
            require(rows, provider + " produced no search results")
            for row in rows:
                validate(row["package"], provider + ":search")
        for alias, provider in available["aliases"].items():
            alias_record = call("pkg", "info", alias + ":libabc", "--index-dir", mirror,
                                "--target", "windows-x64-gnu", "--offline")["package"]
            require(alias_record == details[provider], "alias changed package identity: " + alias)

        # Queryability, a source recipe and a portable payload have different meanings.
        metadata = validate(call("pkg", "info", "winget:Tools.Libabc@1.0.0", "--index-dir", mirror,
                                 "--target", "windows-x64-gnu", "--offline")["package"], "metadata-only")
        require(metadata["source"] is None and metadata["recipeWarning"], metadata)
        require(details["homebrew"]["source"]["urls"] and
                "payload" not in details["homebrew"]["source"], details["homebrew"])
        require(details["winget"]["source"]["payload"] == "binary", details["winget"])
        require(isinstance(details["conda-forge"]["revision"], dict), "Conda revision was flattened")

        # The schema rejects malformed shared fields while preserving provider extensions.
        for path, bad in ((["format"], "cx-package/99"), (["dependencies"], [{"name": "fmt"}]),
                          (["source", "sha256"], "invalid"), (["provenance", "commit"], "main")):
            damaged = deepcopy(details["homebrew"])
            parent = damaged
            for key in path[:-1]:
                parent = parent[key]
            parent[path[-1]] = bad
            require(not validator.is_valid(damaged), "schema accepted invalid " + ".".join(path))

        for alias, repo, commit in (("team", native, registry_commit),
                                    ("single", library, source_commit)):
            registered = call("registry", "manage", "add", alias, repo, "--ref", "main", "--offline")
            require(registered["source"]["commit"] == commit, registered)
            info = validate(call("pkg", "info", alias + ":libabc", "--offline")["package"], alias + ":info")
            found = call("pkg", "search", "libabc", "--registry", alias, "--offline")["packages"]
            validate(found[0]["package"], alias + ":search")
            added = call("add", alias + ":libabc@1.2.3", "--offline")
            locked = validate(added["upstream"][alias + ":libabc"], alias + ":locked")
            require(info["source"]["sha256"] == linked["source"]["sha256"] ==
                    locked["source"]["sha256"], locked)
            require(locked["provenance"]["commit"] == commit, locked)
            if alias == "team":
                require(locked["sourceProvenance"]["commit"] == source_commit, locked)
            before = (project / "cx.lock").read_bytes()
            call("pkg", "fetch", "--locked", "--offline")
            require((project / "cx.lock").read_bytes() == before, "locked fetch moved the lock")
            call("remove", "libabc", "--offline")
        direct = call("add", library, "--ref", source_commit, "--offline")
        record = validate(direct["upstream"]["git:libabc"], "direct-git:locked")
        require(record["provider"] == "cx" and record["provenance"]["commit"] == source_commit, record)

    result = {"format": "cx-registry-contract-tests/1", "passed": True,
              "binarySha256": sha256(cx.read_bytes()).hexdigest(), "providers": sorted(expected),
              "checks": calls, "records": records}
    if args.out:
        args.out.write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    print(f"Validated {len(records)} package records from {len(expected)} built-in providers and Git")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", required=True, type=Path)
    parser.add_argument("--tmp", required=True, type=Path)
    parser.add_argument("--out", type=Path)
    main(parser.parse_args())
