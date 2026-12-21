#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Prove the extracted core SDK runs without another compiler or build tool."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

WIN = os.name == "nt"

# These are standalone user programs. Supply no checkout include paths,
# fetched dependencies, test harness or explicit third_party search path.
CORE_CONSUMER = r"""#include <cx/core.hpp>
#include <cstdio>
int main() {
    using Score = cx::Bounded<int, 0, 99>;
    auto score = Score::make(21);
    if (!score || Score::make(100)) return 1;
    auto twice = cx::core::try_mul(score->value(), 2);
    if (!twice) return 2;
    std::printf("%d\n", *twice);
}
"""

MODEL_CONSUMER = r"""#include <cx/core/model.hpp>
#include <cx/core/async.hpp>
#include <cstdio>
int main() {
    using Score = cx::Bounded<int, 0, 99>;
    auto score = cx::core::json::parse<Score>("42");
    if (!score || cx::core::json::parse<Score>("100")) return 1;
    cx::core::async::Channel<int> channel(1);
    if (!channel.send(score->value())) return 2;
    channel.close();
    auto result = channel.receive();
    if (!result) return 3;
    std::printf("%d\n", *result);
}
"""


def require(ok, reason):
    if not ok:
        raise RuntimeError(str(reason)[-1400:])


def exercise(sdk, root, digest):
    index = json.loads((sdk / "toolchain.json").read_bytes())
    require(index.get("profile") == "core", "wrong profile")
    require("selfHost" not in index, "unexpected self-host inputs")
    for path in index["files"]:
        require("/cxc-bootstrap/" not in "/" + path and not path.endswith("self-host.json")
                and not path.startswith(("examples/", "sdk/usr/lib/cx/examples/")),
                "developer file in application distribution " + path)
    require(hashlib.sha256((sdk / "toolchain.json").read_bytes()).hexdigest() == digest, "wrong manifest")
    evidence = []
    for folder in ("tmp", "home", "one"):
        (root / folder).mkdir()
    if WIN:
        system = Path(os.environ["SystemRoot"])
        env = {k: os.environ[k] for k in ("SystemRoot", "WINDIR", "COMSPEC", "PATHEXT") if k in os.environ}
        env.update(PATH=str(system / "System32"), USERPROFILE=str(root / "home"),
                   TMP=str(root / "tmp"), TEMP=str(root / "tmp"),
                   NO_COLOR="1", GIT_CONFIG_NOSYSTEM="1", GIT_CONFIG_GLOBAL="NUL",
                   GIT_TERMINAL_PROMPT="0", CX_SDK_STORE=str(root / "store"),
                   CX_TARGET_STORE=str(root / "targets"))
    else:
        env = {}
        isolate = shutil.which("bwrap")
        require(isolate, "the outer test needs bubblewrap")

    def call(folder, *args, error=False, compiler=False):
        if WIN:
            command = [sdk / ("lib/cxc/bin/cxc.exe" if compiler else "bin/cx.exe")]
        else:
            # Zero host executables inside /usr, no network, no host compilers
            # and no fallback packages from an existing user cache.
            command = [isolate, "--unshare-all", "--die-with-parent", "--clearenv",
                       "--tmpfs", "/tmp", "--proc", "/proc", "--dev", "/dev", "--dir", "/usr",
                       "--dir", "/etc", "--symlink", "usr/bin", "/bin", "--symlink", "usr/lib", "/lib",
                       "--symlink", "usr/lib", "/lib64", "--ro-bind", sdk, "/cx", "--bind", root,
                       "/work", "--chdir", "/work/" + folder, "--setenv", "HOME", "/work/home",
                       "--setenv", "CX_SDK_STORE", "/work/store", "--setenv", "CX_TARGET_STORE",
                       "/work/targets", "--", "/cx/bin/cxc" if compiler else "/cx/bin/cx"]
        if not compiler:
            command.append("--json")
        result = subprocess.run([*command, *args], cwd=root / folder, env=env, capture_output=True,
                                timeout=1200, stdin=subprocess.DEVNULL)
        require((result.returncode != 0) == error, (args, result.returncode, result.stdout[-900:], result.stderr[-800:]))
        data = None if compiler else json.loads(result.stdout)
        if error and not compiler:
            require(data.get("ok") is False, (args, data))
        print("rejected" if error else "ok", *args[:3], flush=True)
        evidence.append(dict(program="cxc" if compiler else "cx", args=list(args),
                             status=result.returncode, expectedFailure=error))
        return data

    prefix = "lib/cxc/" if WIN else "sdk/usr/lib/cx/lib/cxc/"
    native = "bin/cxc-native.exe" if WIN else "bin/cxc-native"
    descriptor = prefix + "share/cxc/sdk.json"
    payload = (sdk / descriptor).read_bytes()
    require(hashlib.sha256(payload).hexdigest() == index["files"][descriptor]["sha256"], descriptor)
    inner = json.loads(payload)
    require(inner.get("profile") == "core" and len(inner["parentSha256"]) == 64, "no Core parent")
    require(native not in inner["files"] and prefix + native not in index["files"]
            and not os.path.lexists(sdk / (prefix + native)), "standalone native compiler retained")
    for rel, pin in inner["files"].items():
        require(index["files"][prefix + rel]["sha256"] == pin, "unbound CXC file " + rel)

    who = call("one", "doctor")
    require(who["compiler"]["family"] == "cxc" and
            who["compiler"]["driverSha256"] == index["cxcDriverSha256"], "other compiler")
    if WIN:
        require(Path(who["cxx"]).resolve().is_relative_to(sdk), "compiler outside package")
    verified = call("one", "toolchain", "verify", "--sha256", digest)
    require(verified[0]["id"] == digest and verified[0]["profile"] == "core" and
            verified[0]["verification"] == "all files", "not verified")
    call("one", "toolchain", "verify", "--sha256", "0" * 64, error=True)
    (root / "one/bare.cpp").write_text("int main(){return 0;}\n")
    call("one", "--backend=native", "--emit-lowir", "bare.cpp", "-o", "bare.ir", compiler=True)
    ir = (root / "one/bare.ir").read_text()
    require("function @main()" in ir and "return i32 0" in ir, "missing in-process native compiler")
    (root / "one/bad.cpp").write_text("int main( {\n")
    call("one", "--backend=native", "--emit-lowir", "bad.cpp", "-o", "bad.ir",
         compiler=True, error=True)
    require(not (root / "one/bad.ir").exists(), "native backend published invalid IR")
    require(call("one", "index", "check")["releases"] > 0, "missing registry")
    # The bundled catalog includes sources relative to the installed CX
    # prefix. Merely validating the catalog does not exercise these paths.
    call("one", "new", "pixels", "--safety", "legacy")
    example = call("one/pixels", "add", "aurora-image", "--offline")
    require({"cx-index:aurora-image", "cx-index:aurora-model"} <= example["resolved"].keys(),
            "missing bundled source or transitive dependency")
    (root/"one/pixels/src/main.cpp").write_text(
        '#include <cstdio>\nimport aurora.image;\n'
        'int main(){ auto p=aurora::shrink2({255,0,0,255},{0,0,255,0});'
        ' std::printf("%d,%d,%d,%d\\n",int(p.r),int(p.g),int(p.b),int(p.a)); }\n')
    lock = root / "one/pixels/cx.lock"
    expected = lock.read_bytes()
    thumbnail = call("one/pixels", "run", "--locked", "--offline")
    require(thumbnail["stdout"].strip() == "255,0,0,128" and lock.read_bytes() == expected,
            "bundled Aurora application or lock mismatch")
    reference = call("one", "doc", "reference", "cx::write", "--offline")
    require(reference["format"] == "cx-core-reference/1" and
            len({row["signature"] for row in reference["matches"]}) == 4 and
            all(row["header"] == "cx/core/io.hpp" for row in reference["matches"]),
            "missing CX Core overloads")
    call("one", "doc", "reference", "cx::missing", "--offline", error=True)
    samples = [
        ("core", CORE_CONSUMER, []),
        ("core_module", CORE_CONSUMER.replace("#include <cx/core.hpp>\n#include <cstdio>",
                                               "#include <cstdio>\nimport cx.core;"), []),
        ("model", MODEL_CONSUMER, []),
        ("standard", 'import std;\nint main(){std::println("{}",42);}\n', []),
        ("embedded", 'import cx.runtime;\nint main(){return cx::rt::println("42") ? 0 : 1;}\n',
         ["--runtime", "freestanding"]),
        ("extension", '#include <cstdio>\nimport cx.json;\nimport cx.testing;\n'
         'int main(){ auto d = cx::json::parse("42"); cx::testing::suite t; '
         'if (t.expect(d && d->integer()==42)) std::puts("42"); return t.result(); }\n', []),
    ]
    for name, src, flags in samples:
        (root / "one" / (name + ".cpp")).write_text(src)
        run = call("one", "run", name + ".cpp", "--offline", "--release", *flags)
        require(run["stdout"].strip() == "42", (name, run))
    call("one", "new", "widget", "--lib")
    require(call("one/widget", "test", "--offline")["passed"] > 0, "no passing tests")
    call("one", "new", "app")
    # Git creates the fixture only. CX must resolve it with the packaged Git.
    repo = root / "one/widget"
    git = str(sdk / "bin/git.exe") if WIN else shutil.which("git")
    git_env = dict(env if WIN else os.environ)
    git_env.update(GIT_CONFIG_NOSYSTEM="1", GIT_CONFIG_GLOBAL=os.devnull, GIT_TERMINAL_PROMPT="0")
    for args in (["init", "-q", "-b", "main", "--template="], ["add", "--", "src", "cx.toml"],
                 ["-c", "user.name=CX test", "-c", "user.email=test@example.invalid",
                  "-c", "commit.gpgSign=false", "-c", "core.hooksPath=/dev/null", "commit", "-qm", "fixture"]):
        created = subprocess.run([git, *args], env=git_env, cwd=repo, check=True,
                                 capture_output=True, timeout=120)
        require(b"error:" not in created.stderr and b"fatal:" not in created.stderr, created.stderr)
    added = call("one/app", "add", "../widget", "--ref", "main")
    require("git:widget" in added["resolved"], "missing git package")
    require(repo.resolve(strict=True) == repo and repo.parent.parent == root, "unexpected fixture path")
    repo.rename(root / "repo-offline")
    run = call("one/app", "run", "--sandbox", "--locked", "--offline")
    require(run["sandbox"] and run["stdout"].strip() == "Hello, app!", run)
    warm = call("one/app", "build", "--locked", "--offline")
    require(warm["compiled"] == 0, "cache missed")
    bundle = call("one/app", "pack", "--locked", "--offline", "--out", "../package",
                  "--smoke", "--split-debug", "--static-runtime")
    require(bundle["verification"]["exitCode"] == 0 and
            bundle["verification"]["archiveSha256"] == bundle["archive"]["sha256"],
            "packaged application failed")
    return dict(schema="cx.core.tests/1", platform=index["platform"], manifest=digest, tests=evidence,
                files=verified[0]["files"], passed=len(evidence))


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--sdk", type=Path, required=True)
    parser.add_argument("--sha256", required=True)
    parser.add_argument("--work", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    options = parser.parse_args()
    options.work.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="cx core ", dir=options.work) as temp:
        report = exercise(options.sdk.resolve(strict=True), Path(temp).resolve(), options.sha256)
    options.out.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print("passed", report["passed"])
