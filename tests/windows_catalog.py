#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Native, snapshot, Git and opt-in live WinGet, Chocolatey and Scoop tests."""
import argparse
from hashlib import sha256
import io
import json
import os
from pathlib import Path
import sqlite3
import subprocess
from tempfile import TemporaryDirectory
import zipfile

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--cx", required=True, type=Path)
parser.add_argument("--tmp", required=True, type=Path)
parser.add_argument("--out", type=Path)
parser.add_argument("--live", action="store_true")
parser.add_argument("--validate", action="store_true")
args = parser.parse_args()
cx = args.cx.resolve(strict=True)
args.tmp.mkdir(parents=True, exist_ok=True)
calls = []
validator = None
if args.validate:
    from jsonschema import Draft202012Validator
    validator = Draft202012Validator(json.loads(
        (Path(__file__).resolve().parents[1] / "schema/automation.schema.json").read_bytes()))
TARGET = "windows-x64-gnu"
report = {"format": "cx-windows-catalog/1", "host": os.name, "target": TARGET,
          "cxSha256": sha256(cx.read_bytes()).hexdigest(), "commands": calls}


def check(value, message):
    if not value:
        raise RuntimeError(str(message))


def run(app, *params, error="", target=TARGET):
    env = dict(os.environ, NO_COLOR="1")
    if "--offline" in params:
        env.update(HTTPS_PROXY="http://127.0.0.1:1", https_proxy="http://127.0.0.1:1",
                   ALL_PROXY="http://127.0.0.1:1", no_proxy="", NO_PROXY="")
    cmd = [cx, *params, "--json"]
    if target:
        cmd += ["--target", target]
    result = subprocess.run(cmd, cwd=app, stdin=subprocess.DEVNULL, capture_output=True,
                            timeout=420, env=env)
    try:
        data = json.loads(result.stdout)
    except ValueError as exc:
        raise RuntimeError((cmd, result.returncode, result.stderr[-600:], result.stdout[:360])) from exc
    check(bool(result.returncode) == bool(error),
          (cmd, result.returncode, result.stderr[-600:], str(data)[:580]))
    if error:
        check(error in ("*", data["error"]["code"]), (error, data["error"]))
    if validator:
        issue = next(validator.iter_errors(data), None)
        check(not issue, (cmd, issue.message[:550] if issue else ""))
    calls.append({"action": params[0], "expectedError": error or None, "exitCode": result.returncode})
    return data


def project(root):
    (root / "src").mkdir(parents=True)
    (root / "cx.toml").write_text('[package]\nname="app"\n', encoding="utf-8")
    (root / "src/main.cpp").write_text('int main(){return 0;}\n')
    return root


def put(file, text):
    file.parent.mkdir(parents=True, exist_ok=True)
    file.write_bytes(text.encode() if isinstance(text, str) else text)


def packed(files):
    buffer = io.BytesIO()
    with zipfile.ZipFile(buffer, "w") as store:
        for name, data in files.items():
            store.writestr(name, data)
    return buffer.getvalue()


def git(repo, *cmd):
    result = subprocess.run(["git", "-c", "user.name=CX", "-c", "user.email=cx@example.invalid",
                             "-c", "core.hooksPath=disabled", "-c", "core.autocrlf=false", *cmd],
                            cwd=repo, check=True, capture_output=True)
    return result.stdout.decode().strip()


def register(app, repo, alias, fmt):
    git(repo, "init", "-q", "-b", "main")
    git(repo, "add", ".")
    git(repo, "commit", "-qm", "registry")
    commit = git(repo, "rev-parse", "HEAD")
    r = run(app, "registry", "manage", "add", alias, repo, "--offline")
    check(r["source"]["format"] == fmt and r["source"]["commit"] == commit, r)
    repo.rename(repo.with_name(repo.name + "-offline"))


def graph(app, key, expected):
    meta = run(app, "pkg", "tree", "--offline", "--locked")["packages"][key]
    root = app / meta["sourceRoot"]
    check(meta["matchesLock"] and root.is_dir() and root.is_relative_to(app / ".cx/store"), meta)
    package = meta["registry"]["upstream"]
    check(package["build"]["frontend"] == "payload", package)
    if expected:
        check(expected in package["build"]["binaryFiles"], package)
    for path in package["build"].get("binaryFiles", []):
        check((root / path).is_file(), path)
    return root


DATA = b"CX inert test file, never executed"
HASH = sha256(DATA).hexdigest()
APP = "Tools.Lumen"
URL = "https://example.invalid/portable.exe"
X64 = {"Architecture": "x64", "InstallerUrl": URL, "InstallerSha256": HASH.upper()}


def manifest(version, **extra):
    return {"PackageIdentifier": APP, "PackageVersion": version, **extra}


def winget(root):
    mirror = root / "winget"
    app = project(root / "client with spaces")
    flags = ["--index-dir", mirror, "--offline"]
    base = mirror / "manifests/t/Tools/Lumen"
    for v in ("1.9", "1.10"):
        put(base / v / (APP + ".yaml"), json.dumps(manifest(v, DefaultLocale="en-US")))
        put(base / v / (APP + ".locale.en-US.yaml"), json.dumps(
            manifest(v, ShortDescription="Lümen", License="MIT", InstallerType="msi")))
        inst = manifest(v, InstallerType="portable", Commands=["lamp"],
                        Installers=[dict(X64, Architecture="x86", InstallerSha256="b" * 64),
                                    dict(X64, Scope="user", Dependencies={"PackageDependencies": [
                                        {"PackageIdentifier": "Test.Runtime", "MinimumVersion": "1.2"}]})])
        put(base / v / (APP + ".installer.yaml"), json.dumps(inst))
    put(base / "1.0" / (APP + ".yaml"), json.dumps(manifest(
        "1.0", InstallerType="msi", Installers=[X64])))
    put(mirror / "archives" / HASH, DATA)
    row = run(app, "pkg", "info", "winget:Tools.Lumen", *flags)["package"]
    check(row["version"] == "1.10" and row["description"] == "Lümen", row)
    check(row["source"]["sha256"] == HASH and row["dependencies"][0]["version"] == ">=1.2", row)
    check(row["winget"]["selectedArchitecture"] == "x64", row)
    unsupported = run(app, "pkg", "info", "winget:Tools.Lumen", *flags, target="linux-x64")["package"]
    check(unsupported["source"] is None and "recipeWarning" in unsupported, unsupported)
    older = run(app, "pkg", "info", "winget:Tools.Lumen@1.9", *flags)["package"]
    check(older["locator"].endswith("@1.9"), older)
    run(app, "add", "winget:Tools.Lumen@1.0", "--as", "setup", *flags, error="recipe")
    run(app, "pkg", "info", "winget:Tools.Lumen@8", *flags, error="version")
    bad = root / "wrong.exe"
    put(bad, b"wrong")
    run(app, "add", "winget:Tools.Lumen", "--as", "lamp", *flags, "--archive", bad,
        error="integrity")
    check(not (app / "cx.lock").exists(), "failed add modified lock")
    register(app, mirror, "tools", "winget")
    reply = run(app, "add", "tools:Tools.Lumen", "--as", "lamp", "--offline")
    check((graph(app, "tools:Tools.Lumen", "lamp.exe") / "lamp.exe").read_bytes() == DATA, reply)
    return reply["packageOnly"]


def msix(root):
    app = project(root / "msix client")
    mirror = root / "msix"
    flags = ["--index-dir", mirror, "--offline"]
    body = json.dumps(manifest("1.0", InstallerType="portable", Installers=[X64])).encode()
    db = root / "index.db"
    handle = sqlite3.connect(db)
    handle.executescript("""
      CREATE TABLE ids(id TEXT); INSERT INTO ids VALUES('Tools.Lumen');
      CREATE TABLE names(name TEXT); INSERT INTO names VALUES('Lumen');
      CREATE TABLE channels(channel TEXT); INSERT INTO channels VALUES('');
      CREATE TABLE versions(version TEXT); INSERT INTO versions VALUES('1.0');
      CREATE TABLE pathparts(parent INTEGER, pathpart TEXT);
      INSERT INTO pathparts VALUES(NULL,'manifests'),(1,'t'),(2,'entry');
      CREATE TABLE manifest(id INTEGER,name INTEGER,version INTEGER,channel INTEGER,
                            pathpart INTEGER,hash BLOB);
    """)
    handle.execute("INSERT INTO manifest VALUES(1,1,1,1,3,?)", (sha256(body).digest(),))
    handle.commit()
    handle.close()
    put(mirror / "source.msix", packed({"Public/index.db": db.read_bytes()}))
    file = mirror / "manifests/t/entry"
    put(file, body)
    row = run(app, "pkg", "info", "winget:tools.lumen", *flags)["package"]
    check(row["winget"]["manifestSha256"] == sha256(body).hexdigest(), row)
    put(file, body + b" ")
    run(app, "pkg", "info", "winget:Tools.Lumen", *flags, error="integrity")
    put(mirror / "source.msix", packed({"Public/index.db": b"invalid"}))
    run(app, "pkg", "search", "Lumen", "-r", "winget", *flags, error="catalog")


def scoop(root):
    app = project(root / "scoop client")
    mirror = root / "scoop"
    args = ["--index-dir", mirror, "--offline"]
    package = {"version": "2.0", "architecture": {"64bit": {"url": URL+"#/lamp.exe", "hash": HASH}},
               "depends": "main/base", "license": {"identifier": "MIT"}, "bin": "lamp.exe"}
    put(mirror / "archives" / HASH, DATA)
    put(mirror / "bucket/lamp.json", json.dumps(package))
    put(mirror / "bucket/setup.json", json.dumps(dict(package, post_install="throw 'not run'")))
    put(mirror / "bucket/missing.json", json.dumps(dict(package, architecture={"32bit": {}})))
    put(mirror / "bucket/digest.json", json.dumps(dict(package, architecture={"64bit": {
        "url": URL, "hash": "12"}})))
    header = packed({"Lib/include/lumen.hpp": "constexpr int value = 42;\n"})
    put(mirror / "archives" / sha256(header).hexdigest(), header)
    put(mirror / "bucket/headers.json", json.dumps({"version": "1.0", "extract_dir": "Lib",
        "url": "https://example.invalid/headers.zip", "hash": sha256(header).hexdigest()}))
    hits = run(app, "pkg", "search", "lamp", "-r", "scoop", *args)["packages"]
    check(hits[0]["name"] == "lamp", hits)
    row = run(app, "pkg", "info", "scoop:lamp", *args)["package"]
    check(row["dependencies"][0]["name"] == "base" and row["license"] == "MIT", row)
    for name, error in (("setup", "recipe"), ("missing", "recipe"), ("digest", "integrity")):
        run(app, "add", "scoop:" + name, *args, error=error)
    register(app, mirror, "bucket", "scoop")
    run(app, "add", "bucket:lamp", "--offline")
    check((graph(app, "bucket:lamp", "lamp.exe") / "lamp.exe").read_bytes() == DATA, row)
    run(app, "add", "bucket:headers", "--offline")
    check((graph(app, "bucket:headers", "") / "include/lumen.hpp").is_file(), "header missing")
    return app


def chocolatey(root):
    app = project(root / "choco client")
    mirror = root / "choco"
    flags = ["--index-dir", mirror, "--offline"]
    for name in ("lamp", "setup", "wrong", "ambiguous"):
        doc = f"""<?xml version="1.0" encoding="utf-8"?>
          <package><metadata><id>{name}</id><version>3.2.1</version>
          <!-- fixture --><description>Light &amp; &#x26A1;<![CDATA[ <lamp>]]></description>
          <dependencies><group targetFramework="native"><dependency id="base" version="[2,3)" />
          </group></dependencies></metadata></package>"""
        files = {name + ".nuspec": doc.replace(">wrong<", ">different<"),
                 "tools/chocolateyinstall.ps1": "throw 'Never run package scripts'"}
        if name == "lamp":
            files["tools/lamp-x64.zip"] = packed({"lamp/bin/lamp.exe": DATA})
            files["tools/lamp-i686.zip"] = packed({"lamp/bin/lamp.exe": b"incorrect"})
        elif name == "ambiguous":
            files["tools/a.zip"] = files["tools/b.zip"] = packed({"x.exe": DATA})
        put(mirror / (name + ".nuspec"), doc)
        put(mirror / (name + ".3.2.1.nupkg"), packed(files))
    record = run(app, "pkg", "info", "chocolatey:lamp", *flags)["package"]
    check(record["description"] == "Light & ⚡ <lamp>" and
          record["dependencies"][0]["framework"] == "native", record)
    for name, error in (("setup", "recipe"), ("wrong", "integrity"), ("ambiguous", "recipe")):
        run(app, "add", "choco:" + name, *flags, error=error)
    invalid = mirror / "invalid.nuspec"
    put(invalid, "<!DOCTYPE package><package/>")
    run(app, "pkg", "info", "choco:lamp", *flags, error="catalog")
    invalid.unlink()
    register(app, mirror, "portable", "choco")
    reply = run(app, "add", "portable:lamp", "--offline")
    path = graph(app, "portable:lamp", "bin/lamp.exe")
    check((path / "bin/lamp.exe").read_bytes() == DATA, reply)
    check(not list(path.rglob("*.ps1")), "selected files unexpectedly contain a script")


def online(root):
    app = project(root / "upstreams")
    inputs = [("winget:jqlang.jq", "wj", "jq.exe"), ("scoop:jq", "sj", "jq.exe"),
              ("choco:ripgrep", "cj", "rg.exe")]
    packages = {}
    for name, alias, program in inputs:
        fmt, term = name.split(":")
        live = run(app, "pkg", "info", name)["package"]
        frozen = run(app, "pkg", "info", name, "--offline")["package"]
        check(frozen == live and not live[fmt]["executesInstaller"], name)
        hits = run(app, "pkg", "search", term, "-r", fmt)["packages"]
        check(any(e["name"].lower() == term.lower() for e in hits), (name, len(hits)))
        result = run(app, "add", live["locator"], "--as", alias)
        directory = graph(app, name, program)
        exe = (directory / program).read_bytes()
        check(exe[:2] == b"MZ", "expected a PE file")
        packages[fmt] = {"locator": live["locator"], "source": live["source"]["integrity"],
                         "programSha256": sha256(exe).hexdigest(), "program": program,
                         "packageOnly": result["packageOnly"]}
    if packages["winget"]["locator"].split("@")[-1] == packages["scoop"]["locator"].split("@")[-1]:
        check(packages["winget"]["programSha256"] == packages["scoop"]["programSha256"],
              "jq publishers disagree")
    report["live"] = packages


with TemporaryDirectory(dir=args.tmp, prefix="cx catalogs ") as tmp:
    root = Path(tmp).resolve()
    report["packageOnly"] = winget(root)
    msix(root)
    header_project = scoop(root)
    if not report["packageOnly"]:
        put(header_project / "src/main.cpp", '#include <lumen.hpp>\nstatic_assert(value==42);\nint main(){}\n')
        run(header_project, "build", "--locked", "--offline")
    chocolatey(root)
    if args.live:
        online(root)
    report["passed"] = True
    if args.out:
        args.out.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print("Windows catalogs passed", len(calls), "commands. Live:", args.live)
