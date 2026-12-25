#!/usr/bin/env python3
"""Conda-forge package and channel checks. Public downloads require --live."""
import argparse
import hashlib
import io
import json
import os
from pathlib import Path
import subprocess
import tarfile
import tempfile
import zipfile

parser = argparse.ArgumentParser()
parser.add_argument("--cx", required=True, type=Path)
parser.add_argument("--tmp", required=True, type=Path)
parser.add_argument("--live", action="store_true")
parser.add_argument("--out", type=Path)
args = parser.parse_args()
cx = args.cx.resolve(strict=True)
args.tmp.mkdir(parents=True, exist_ok=True)
report = {"format": "cx-conda-forge-test/1", "live": args.live, "passed": False,
          "binarySha256": hashlib.sha256(cx.read_bytes()).hexdigest()}

def check(ok, reason):
    if not ok:
        raise RuntimeError(reason)

def call(root, *cmd, code=0):
    argv = [str(cx), *map(str, cmd), "--json"]
    env = dict(os.environ, NO_COLOR="1")
    if "--offline" in cmd:
        env.update(HTTPS_PROXY="http://127.0.0.1:1", https_proxy="http://127.0.0.1:1",
                   ALL_PROXY="http://127.0.0.1:1", NO_PROXY="", no_proxy="")
    r = subprocess.run(argv, cwd=root, text=True, capture_output=True, env=env, timeout=500)
    check(r.returncode == code, f"{argv} in {root} returned {r.returncode}\n"
          f"{r.stdout[-1800:]}\n{r.stderr[-1400:]}")
    return json.loads(r.stdout)

def git(root, *cmd):
    result = subprocess.run(["git", "-c", "user.name=CX Test", "-c",
                             "user.email=cx-test@example.invalid", "-c", "core.autocrlf=false",
                             "-c", "core.hooksPath=disabled", *cmd], cwd=root, capture_output=True,
                            text=True, timeout=45)
    check(result.returncode == 0, result.stderr)
    return result.stdout.strip()

def project(root, program, metadata=""):
    (root / "src").mkdir(parents=True)
    (root / "cx.toml").write_text('[package]\nname="sample"\n' + metadata)
    (root / "src/main.cpp").write_text(program)
    return root

def run(root):
    before = (root / "cx.lock").read_bytes()
    call(root, "lock", "--locked", "--offline")
    plan = call(root, "project", "plan", "--locked", "--offline")
    check(plan["status"] == "planned" and not plan["downloads"], "incomplete plan")
    result = call(root, "run", "--locked", "--offline", "--sandbox", "-j", "1")
    check(result["exitCode"] == 0 and result["stdout"].strip() == "42" and result["sandbox"],
          "bad sandboxed client result")
    check(before == (root / "cx.lock").read_bytes(), "offline run changed cx.lock")
    return call(root, "pkg", "tree", "--locked", "--offline")

def zstd(raw):
    # A single-segment frame with a raw block. No zstd executable or Python
    # extension is needed for local fixtures on either platform.
    check(len(raw) <= 128 * 1024, "oversized fixture")
    return (b"\x28\xb5\x2f\xfd\xa0" + len(raw).to_bytes(4, "little")
            + ((len(raw) << 3) | 1).to_bytes(3, "little") + raw)

def tar(files, legacy=False):
    buf = io.BytesIO()
    with tarfile.open(fileobj=buf, mode="w:bz2" if legacy else "w") as tf:
        for name, content in files.items():
            entry = tarfile.TarInfo(name)
            if content is None:
                entry.type = tarfile.SYMTYPE
                entry.linkname = "../../escape"
                tf.addfile(entry)
            else:
                raw = content.encode()
                entry.size = len(raw)
                tf.addfile(entry, io.BytesIO(raw))
    return buf.getvalue() if legacy else zstd(buf.getvalue())

def package(channel, index, name, version, build, files, deps=(), legacy=False, broken=None):
    folder = index["info"]["subdir"]
    stem = f"{name}-{version}-{build}"
    filename = stem + (".tar.bz2" if legacy else ".conda")
    data = {"name": name, "version": version, "build": build, "subdir": folder,
            "build_number": int(build.rsplit("_", 1)[1]), "depends": list(deps), "license": "MIT"}
    internal = dict(data)
    if broken == "identity":
        internal["name"] = "imposter"
    if broken == "platform":
        internal["subdir"] = "osx-64"
    paths = [{"_path": path, "path_type": "hardlink", "size_in_bytes": len(value.encode()),
              "sha256": hashlib.sha256(value.encode()).hexdigest()}
             for path, value in files.items() if value is not None]
    if broken == "manifest":
        paths[0]["sha256"] = "a" * 64
    if broken == "relocation":
        paths[0]["prefix_placeholder"] = "/opt/conda"
    info = {"info/index.json": json.dumps(internal),
            "info/paths.json": json.dumps({"paths_version": 1, "paths": paths})}
    if legacy:
        raw = tar({**info, **files}, legacy=True)
    else:
        buf = io.BytesIO()
        with zipfile.ZipFile(buf, "w") as wrapper:
            wrapper.writestr("metadata.json", '{"conda_pkg_format_version":2}')
            wrapper.writestr("info-" + stem + ".tar.zst", tar(info))
            wrapper.writestr("pkg-" + stem + ".tar.zst", tar(files))
        raw = buf.getvalue()
    data.update(sha256=hashlib.sha256(raw).hexdigest(), size=len(raw), timestamp=500)
    if broken == "checksum":
        data["sha256"] = "0" * 64
    if broken == "weak":
        data.pop("sha256")
        data["md5"] = "a" * 32
    index["packages" if legacy else "packages.conda"][filename] = data
    (channel / folder).mkdir(exist_ok=True, parents=True)
    (channel / folder / filename).write_bytes(raw)
    return filename

PROGRAM = '#include <libabc.hpp>\n#include <cstdio>\nint main(){std::printf("%d\\n",abc());}\n'
JSON = r"""#include <nlohmann/json.hpp>
#include <cstdio>
int main(){nlohmann::json j={{"answer",42}}; std::printf("%d\n",j.at("answer").get<int>());}
"""
FMT = r"""#define FMT_HEADER_ONLY
#include <fmt/format.h>
#include <cstdio>
int main(){std::puts(fmt::format("{}",42).c_str());}
"""
SPDLOG = r"""#define SPDLOG_FMT_EXTERNAL
#define FMT_HEADER_ONLY
#include <spdlog/spdlog.h>
int main() {
    spdlog::set_pattern("%v");
    spdlog::info("{}", 42);
}
"""
EIGEN = r"""#include <eigen3/Eigen/Core>
#include <cstdio>
int main(){Eigen::Vector2i a{2,4}, b{3,9}; std::printf("%d\n",a.dot(b));}
"""

def local(tmp):
    channel = tmp / "a channel"
    sections = {}
    for system in ("linux-64", "linux-aarch64", "win-64", "noarch"):
        sections[system] = {"info": {"subdir": system}, "packages": {}, "packages.conda": {},
                            "removed": []}
    noarch = sections["noarch"]
    for v in ("1.4.0", "1.9.2", "1.10.0", "2.0.0rc1", "2.0.0"):
        package(channel, noarch, "numbers", v, "h012_0",
                {"include/numbers.hpp": "inline int base(){return 40;}\n"}, legacy=True)
    for system in ("linux-64", "linux-aarch64", "win-64"):
        index = sections[system]
        prefix = "Library/" if system == "win-64" else ""
        files = {prefix + "include/libabc.hpp": '#include "numbers.hpp"\n'
                 'inline int abc(){return base()+2;}\n',
                 "bin/.libabc-post-link.sh": "echo unsafe > \"$PREFIX/forbidden\"\n"}
        for number in (0, 1):
            package(channel, index, "libabc", "2.3.4", f"custom_{number}", files,
                    ["numbers >=1.9,<2.0a0 h*_0", "libgcc >=12", "__glibc >=2.17"])
        removed = package(channel, index, "libabc", "3.4.5", "custom_2", files)
        index["removed"].append(removed)
        for key in ("identity", "platform", "manifest", "checksum", "weak", "relocation"):
            package(channel, index, key, "1.0", "h2_0", files, broken=key)
        package(channel, index, "link", "1.0", "h2_0", {prefix + "include/linked": None})
        package(channel, index, "escape", "1.0", "h2_0", {"../escape": "unsafe"})
        package(channel, index, "tool", "3.1", "release_0",
                {"bin/tool": "not executed", "bin/.tool-post-link.sh": "exit 1"})
        package(channel, index, "badmatch", "1.0", "h2_0", files, ["numbers >=8,<10"])
    for system, index in sections.items():
        data = json.dumps(index).encode()
        if system == "noarch":
            (channel / system / "repodata.json").write_bytes(data)
        else:
            (channel / system / "current_repodata.json.zst").write_bytes(zstd(data))

    app = project(tmp / "consumer", PROGRAM)
    opts = ["--index-dir", channel, "--offline"]
    sync = call(app, "registry", "manage", "sync", "conda-forge", *opts)
    check(sync["indexes"]["conda-forge"]["packages"] >= 10, "channel sync omitted records")
    match = call(app, "pkg", "search", "libabc", "--registry", "conda", *opts)["packages"][0]
    check(match["package"]["locator"] == "conda-forge:libabc@2.3.4", "removed build selected")
    for target, platform in [("linux-x64", "linux-64"), ("linux-arm64", "linux-aarch64"),
                             ("windows-x64-gnu", "win-64")]:
        info = call(app, "pkg", "info", "conda:libabc@2.3.4#0", "--target", target, *opts)["package"]
        check(info["revision"]["subdir"] == platform and info["revision"]["buildNumber"] == 0,
              "wrong platform or explicit build")
    before = (app / "cx.toml").read_bytes()
    for name in ("identity", "platform", "manifest", "checksum", "weak", "relocation",
                 "escape", "link", "badmatch"):
        fail = call(app, "add", "conda-forge:" + name, *opts, code=1)
        check(fail["error"]["code"] in ("archive", "path", "integrity", "adapter", "missing"),
              f"unexpected error {fail}")
        check(not (app / "cx.lock").exists() and (app / "cx.toml").read_bytes() == before,
              "failed edit changed consumer files")
    added = call(app, "add", "conda:libabc", *opts)
    check(added["constraint"] == "conda-forge:libabc", "lost registry identity")
    record = added["upstream"]["conda-forge:libabc"]
    check(record["revision"]["build"] == "custom_1" and record["build"]["kind"] == "headers",
          "incorrect Conda artifact selection")
    check(record["source"]["payloadSha256"] and record["source"]["infoSha256"],
          "nested streams are unaccounted for")
    check(added["resolved"]["conda-forge:numbers"] == "1.10.0", "incorrect MatchSpec resolution")
    tree = run(app)
    check(any(e["from"] == "conda-forge:libabc" and e["to"] == "conda-forge:numbers"
              for e in tree["edges"]), "lost noarch dependency")
    call(app, "registry", "manage", "audit", *opts)
    tools = project(tmp / "tool", "int main(){}")
    entry = call(tools, "add", "conda-forge:tool", *opts)["upstream"]["conda-forge:tool"]
    check(entry["build"]["kind"] == "binary", "executable became a library")
    pin = project(tmp / "pinned", PROGRAM, '[adapters.libabc]\nconda-build="custom_0"\n')
    entry = call(pin, "add", "conda-forge:libabc", *opts)["upstream"]["conda-forge:libabc"]
    check(entry["revision"]["build"] == "custom_0", "build string not pinned")
    call(pin, "registry", "manage", "audit", *opts)
    git(channel, "init", "-q", "-b", "main")
    git(channel, "add", ".")
    git(channel, "commit", "-qm", "Publish a complete offline channel")
    checkout = git(channel, "rev-parse", "HEAD")
    mirror = project(tmp / "git consumer", PROGRAM)
    source = call(mirror, "registry", "manage", "add", "inhouse", channel, "--offline")["source"]
    check(source["format"] == "conda-forge" and source["commit"] == checkout,
          "git channel was not detected or pinned")
    channel.rename(tmp / "unavailable")
    run(pin)
    preview = call(mirror, "add", "inhouse:libabc", "--offline", "--dry-run")
    check(not preview["applied"] and not (mirror / "cx.lock").exists(), "Git preview wrote lock")
    via_git = call(mirror, "add", "inhouse:libabc", "--offline")["upstream"]
    check(via_git["inhouse:libabc"]["source"]["sha256"] == record["source"]["sha256"] and
          via_git["inhouse:numbers"]["version"] == "1.10.0", "Git selected different archives")
    run(mirror)
    report["local"] = {"noarch": "1.10.0", "pinnedBuild": "custom_0",
                       "git": True, "negativeChecks": 9, "subdirs": list(sections)}

def online(tmp):
    client = project(tmp / "public", JSON)
    hits = call(client, "pkg", "search", "nlohmann_json", "--registry", "conda-forge")
    check(any(p["name"] == "nlohmann_json" for p in hits["packages"]), "Anaconda API search failed")
    sync = call(client, "registry", "manage", "sync", "conda-forge")
    count = sync["indexes"]["conda-forge"]["packages"]
    check(count > 5000, "incomplete channel")
    binary = []
    for name, spec, program in [("nlohmann_json", "3.12.0", JSON), ("eigen", "3.4.0#0", EIGEN),
                                ("fmt", "12.2.1", FMT), ("spdlog", "1.17.0#2", SPDLOG)]:
        # One project fixture per package keeps their header roots isolated.
        # Build number zero appears in both archive formats for Eigen 3.4.
        # Pin the exact legacy build to cover the bzip2 reader on each host.
        legacy = "h2d74725_0" if os.name == "nt" else "h4bd325d_0"
        adapter = f'[adapters.eigen]\nconda-build="{legacy}"\n' if name == "eigen" else ""
        root = client if name == "nlohmann_json" else project(tmp / name, program, adapter)
        coord = "conda-forge:" + name
        coordinate = coord + "@" + spec
        if root == client:
            call(root, "pkg", "info", coordinate, "--offline")
        result = call(root, "add", coordinate, "--direct")
        pkg = result["upstream"][coord]
        check(pkg["build"]["kind"] == "headers" and not pkg["conda-forge"]["scriptsExecuted"],
              "unexpected Conda build mode")
        expected = "tar.bz2" if name == "eigen" else "conda"
        check(pkg["conda-forge"]["archiveFormat"] == expected, f"unexpected archive type for {name} {pkg['revision']}")
        tree = run(root)
        if name == "spdlog":
            check(result["resolved"]["conda-forge:fmt"] == "12.1.0",
                  "spdlog failed to restrict the transitive fmt dependency")
            check(any(edge["from"] == coord and edge["to"] == "conda-forge:fmt"
                      for edge in tree["edges"]), "missing spdlog → fmt edge")
        audit = call(root, "registry", "manage", "audit", "--offline")
        check(not audit["alerts"] and not audit["unavailable"], "false or incomplete offline audit")
        binary.append({"name": name, "version": pkg["version"], "sha256": pkg["source"]["sha256"],
                       "build": pkg["revision"], "format": expected,
                       "dependencies": {k: v for k, v in result["resolved"].items()
                                        if k.startswith("conda-forge:") and k != coord}})
    report["public"] = {"catalog": count, "builds": binary, "stdout": "42"}

with tempfile.TemporaryDirectory(dir=args.tmp, prefix="CX conda ") as tmp:
    root = Path(tmp)
    local(root)
    if args.live:
        online(root)
report["passed"] = True
body = json.dumps(report, indent=2) + "\n"
if args.out:
    args.out.write_text(body)
print(body, end="")
