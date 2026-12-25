#!/usr/bin/env python3
"""Homebrew and Linuxbrew integration tests. Network access is opt-in."""
import argparse
import hashlib
import io
import json
import os
from pathlib import Path
import subprocess
import tempfile
import zipfile

parser = argparse.ArgumentParser()
parser.add_argument("--cx", required=True, type=Path)
parser.add_argument("--tmp", required=True, type=Path)
parser.add_argument("--live", action="store_true", help="also retrieve public formulae and bottles")
parser.add_argument("--out", type=Path)
args = parser.parse_args()
cx = args.cx.resolve(strict=True)
args.tmp.mkdir(parents=True, exist_ok=True)
results = {"format": "cx-homebrew-test/1", "passed": False, "live": args.live,
           "binarySha256": hashlib.sha256(cx.read_bytes()).hexdigest()}

def check(value, why):
    if not value:
        raise RuntimeError(why)

def call(root, *cmd, code=0, machine=True):
    argv = [str(cx), *map(str, cmd), *(["--json"] if machine else [])]
    env = dict(os.environ, NO_COLOR="1")
    if "--offline" in cmd:
        env.update(HTTPS_PROXY="http://127.0.0.1:1", https_proxy="http://127.0.0.1:1",
                   ALL_PROXY="http://127.0.0.1:1", NO_PROXY="", no_proxy="")
    result = subprocess.run(argv, cwd=root, env=env, text=True, capture_output=True, timeout=420)
    check(result.returncode == code, f"{argv} in {root} returned {result.returncode}\n"
          f"{result.stdout[-1600:]}\n{result.stderr[-1800:]}")
    return json.loads(result.stdout) if machine else result.stdout.strip()

def project(root, source, settings=""):
    (root / "src").mkdir(parents=True)
    (root / "cx.toml").write_text('[package]\nname="sample"\n' + settings)
    (root / "src/main.cpp").write_text(source)
    return root

def run(root, answer):
    before = (root / "cx.lock").read_bytes()
    call(root, "lock", "--locked", "--offline")
    plan = call(root, "project", "plan", "--locked", "--offline")
    check(not plan["downloads"] and plan["status"] == "planned", "lock is incomplete")
    run_args = ["--sandbox"] if os.name != "nt" else []
    output = call(root, "run", "--locked", "--offline", "-j", "2", *run_args)
    check(output["exitCode"] == 0 and output["stdout"].strip() == answer,
          f"unexpected program output {output}")
    if run_args:
        check(output["sandbox"], "program was not isolated")
    check((root / "cx.lock").read_bytes() == before, "locked use changed cx.lock")
    return call(root, "pkg", "tree", "--locked", "--offline")

def archive(mirror, files):
    payload = io.BytesIO()
    with zipfile.ZipFile(payload, "w") as target:
        for key, body in files.items():
            target.writestr(key, body)
    raw = payload.getvalue()
    digest = hashlib.sha256(raw).hexdigest()
    (mirror / "archives").mkdir(exist_ok=True)
    (mirror / "archives" / digest).write_bytes(raw)
    return digest

def formula(name, sha, revision=0):
    return {"name": name, "desc": "Fixture " + name, "tap": "homebrew/core",
            "versions": {"stable": "1.2.3"}, "revision": revision,
            "urls": {"stable": {"url": "https://example.invalid/" + name + ".zip",
                                "checksum": sha}},
            "ruby_source_checksum": {"sha256": "a" * 64}, "build_dependencies": ["cmake"]}

def git(root, *cmd):
    result = subprocess.run(["git", "-c", "user.name=CX Test", "-c",
                              "user.email=cx-test@example.invalid", "-c", "core.autocrlf=false",
                              "-c", "core.hooksPath=disabled", *cmd], cwd=root, capture_output=True,
                             text=True, timeout=45)
    check(result.returncode == 0, result.stderr)
    return result.stdout.strip()

PROGRAM = '#include <libabc.hpp>\n#include <cstdio>\nint main(){std::printf("%d\\n",abc());}\n'
MAGIC = r"""#include <magic_enum/magic_enum.hpp>
#include <cstdio>
enum class Color { red, green, blue };
int main(){
    auto value = magic_enum::enum_name(Color::green);
    std::printf("%.*s\n", int(value.size()), value.data());
    return value == "green" ? 0 : 1;
}
"""
LOG = """#include <spdlog/spdlog.h>
#if !defined(SPDLOG_COMPILED_LIB) || !defined(SPDLOG_FMT_EXTERNAL)
#error Expected spdlog with external fmt
#endif
int main(){ spdlog::set_pattern("%v"); spdlog::info("CX {}", 42); }
"""
PIN = "6e7c44838eb0d87dcd4188cdee1dd6b10d53bc45"

def local(root):
    mirror = root / "mirror"
    mirror.mkdir()
    leaf = archive(mirror, {"leaf/include/numbers.hpp": "inline int base(){return 40;}\n"})
    raw = archive(mirror, {"abc/include/libabc.hpp": '#include "numbers.hpp"\n'
                           'inline int abc(){return base()+2;}\n'})
    bottle = archive(mirror, {"colors/1.2.3_2/include/libabc.hpp": "inline int abc(){return 42;}\n",
                             "colors/1.2.3_2/.brew/colors.rb": 'raise "must not execute"',
                             "colors/1.2.3_2/CMakeLists.txt": "execute_process(COMMAND forbidden)"})
    wrapper = formula("libabc", raw, 2)
    wrapper.update(dependencies=["numbers"], optional_dependencies=["ignored"],
                   uses_from_macos=[{"helper": "build"}], test_dependencies=["testonly"],
                   variations={"arm64_linux": {"dependencies": ["armdep"]},
                               "x86_64_linux": {"build_dependencies": ["ninja"]}})
    colors = formula("colors", raw, 2)
    colors["bottle"] = {"stable": {"rebuild": 3, "files": {
        "all": {"sha256": bottle, "url": "https://example.invalid/colors.zip",
                "cellar": ":any_skip_relocation"}}}}
    disabled = dict(formula("retired", raw), disabled=True, disable_reason="withdrawn")
    unsafe = dict(formula("unsigned", raw))
    unsafe["urls"]["stable"]["checksum"] = "invalid"
    data = [wrapper, formula("numbers", leaf), colors, disabled, unsafe,
            formula("libcompat@2", raw)]
    catalog = mirror / "formula.json"
    catalog.write_text(json.dumps(data))
    app = project(root / "api client", PROGRAM)
    snapshot = ["--index-dir", mirror, "--offline"]
    aliases = call(app, "registry", "manage", "list")["aliases"]
    check(aliases["linuxbrew"] == aliases["brew"] == "homebrew", "different catalog identities")
    sync = call(app, "registry", "manage", "sync", "linuxbrew", *snapshot)
    check(sync["indexes"]["homebrew"]["packages"] == len(data), "missing formulae")
    match = call(app, "pkg", "search", "libabc", "-r", "brew", *snapshot)["packages"][0]
    check(match["package"]["locator"] == "homebrew:libabc@1.2.3#2", "revision was lost")
    arm = call(app, "pkg", "info", "linuxbrew:libabc", "--target", "linux-arm64", *snapshot)["package"]
    check(arm["homebrew"]["variation"] == "arm64_linux" and
          {e["name"] for e in arm["dependencies"] if e["role"] == "target"} == {"armdep"},
          "wrong target variant")
    check(call(app, "pkg", "info", "homebrew:libcompat@2@stable", *snapshot)["package"]["name"]
          == "libcompat@2", "versioned formula mismatch")
    before = (app / "cx.toml").read_bytes()
    for spec in ("retired", "unsigned", "libabc@1.2.3#1"):
        call(app, "add", "brew:" + spec, *snapshot, code=1)
    wrong = mirror / "archives" / leaf
    failure = call(app, "add", "homebrew:libabc", "--archive", wrong, *snapshot, code=1)
    check(failure["error"]["code"] == "integrity", "wrong archive accepted")
    preview = call(app, "add", "linuxbrew:libabc@1.2.3", "--as", "numbers_api", "--dry-run", *snapshot)
    check(not preview["applied"] and (app / "cx.toml").read_bytes() == before
          and not (app / "cx.lock").exists(), "failed or previewed edit mutated the project")
    added = call(app, "add", "linuxbrew:libabc@1.2.3", "--as", "numbers_api", *snapshot)
    check(added["constraint"] == "homebrew:libabc@1.2.3", "noncanonical dependency")
    check(set(added["upstream"]) == {"homebrew:libabc", "homebrew:numbers"},
          "unexpected tools or missing transitive dependency")
    tree = run(app, "42")
    check(any(e["from"] == "homebrew:libabc" and e["to"] == "homebrew:numbers"
              for e in tree["edges"]), "missing indirect edge")
    lock = (app / "cx.lock").read_bytes()
    check(not call(app, "registry", "manage", "audit", *snapshot)["alerts"], "false audit alert")
    wrapper["disabled"] = True
    catalog.write_text(json.dumps(data))
    check(call(app, "registry", "manage", "audit", "linuxbrew", *snapshot, code=1)["alerts"] == 1,
          "did not report withdrawal")
    check((app / "cx.lock").read_bytes() == lock, "audit moved the lock")
    bundle = root / "bundle"
    call(app, "pkg", "fetch", "--locked", "--offline", "--out", bundle)
    other = project(root / "isolated", PROGRAM)
    (other / "cx.toml").write_bytes((app / "cx.toml").read_bytes())
    (other / "cx.lock").write_bytes(lock)
    call(other, "pkg", "fetch", "--from", bundle, "--offline", "--locked")
    run(other, "42")
    cached = other / ".cx/store" / tree["packages"]["homebrew:numbers"]["registry"]["release"]["source"]["sha256"]
    (cached / "src/include/numbers.hpp").write_text("deliberate damage")
    check(call(other, "build", "--locked", "--offline", code=1)["error"]["code"] == "integrity",
          "modified cache was used")
    bottled = project(root / "bottle", PROGRAM, '[adapters.paint]\nbottle="headers"\n')
    record = call(bottled, "add", "homebrew:colors", "--as", "paint", *snapshot)["upstream"]["homebrew:colors"]
    check(record["source"]["sha256"] == bottle and record["build"]["frontend"] == "payload",
          "bottle incorrectly imported as source")
    run(bottled, "42")
    call(bottled, "registry", "manage", "audit", *snapshot)
    results["offline"] = {"packages": len(data), "transitive": True, "bottle": True,
                          "tamperRejected": True, "bundle": True}

def tap(root):
    source = root / "brew tap"
    folder = source / "Formula/l"
    folder.mkdir(parents=True)
    sha = archive(source, {"include/libabc.hpp": "inline int abc(){return 42;}\n",
                           "LICENSE": "test"})
    marker = (root / "ruby-ran").as_posix()
    lines = ('class Libabc < Formula\n  desc "API"\n  url "https://example.invalid/api-v1.2.3.zip"\n'
             f'  sha256 "{sha}"\n  depends_on "cmake" => :build\n'
             '  def install\n    system "false"\n'
             f'    File.write("{marker}", "unsafe")\n  end\nend\n')
    (folder / "libabc.rb").write_text(lines)
    (folder / "literal.rb").write_text(lines.replace("api-v1.2.3", "api-#{version}"))
    # Ruby does not require a space between a control keyword and its condition.
    # None of these branches may silently become an unconditional dependency.
    controls = {
            "if_parens": "if(false)", "unless_parens": "unless(true)",
            "case_parens": "case(1)", "while_parens": "while(false)",
            "until_parens": "until(true)", "for_loop": "for item in []",
            "begin_block": "begin"}
    for name, control in controls.items():
        branch = '  ' + control + '\n    depends_on "unselected"\n  end\n'
        file = source / "Formula" / name[0] / (name + ".rb")
        file.parent.mkdir(parents=True, exist_ok=True)
        file.write_text(lines.replace("  def install", branch + "  def install"))
    computed = {
        "since_modifier": '  uses_from_macos "leaf", since: :big_sur if(false)\n',
        "since_computed": '  uses_from_macos "leaf", since: computed_version\n',
        "disable_modifier": '  disable! date: "2020-01-01", because: :unsupported if(false)\n',
        "deprecate_modifier": '  deprecate! because: :unmaintained unless(true)\n',
        "status_expression": '  disable! because: "unsupported" + computed_reason\n',
        "opaque_guard": '  test && depends_on("unselected")\n',
        "cellar_modifier": '  bottle do\n    sha256 cellar: :any_skip_relocation if(false), '
                           'all: "' + sha + '"\n  end\n',
        "unindented": 'depends_on "unselected"\n',
        "eval_string": '  eval(\'depends_on "unselected"\')\n',
        "unknown_macro": '  declare_runtime_dependencies("unselected")\n',
        "unknown_bottle": '  bottle do\n    customize("unselected")\n  end\n',
        "guarded_and": '  true && depends_on("unselected")\n',
        "guarded_or": '  false || depends_on("unselected")\n',
        "wrapped_dep": '  wrapper(depends_on("unselected"))\n',
        "bottle_url": '  bottle do\n    root_url("https://example.invalid/v1" + "/v2")\n  end\n',
        "bottle_hash": '  bottle do\n    sha256 x86_64_linux: "' + sha + '" + "bad"\n  end\n',
        "bottle_manifest": '  bottle do\n    manifest_sha256("' + sha + '" + "bad")\n  end\n',
        "patch_url": '  patch do\n    url("https://example.invalid/base" + "/patch")\n'
                     '    sha256("' + sha + '")\n  end\n',
        "patch_hash": '  patch do\n    url("https://example.invalid/patch")\n'
                      '    sha256("' + sha + '" + "bad")\n  end\n'}
    for name, snippet in computed.items():
        file = source / "Formula" / name[0] / (name + ".rb")
        file.parent.mkdir(parents=True, exist_ok=True)
        file.write_text(lines.replace("  def install", snippet + "  def install"))
    calls = lines.replace('desc "API"', 'desc("API")').replace(
        'url "https://example.invalid/api-v1.2.3.zip"',
        'url("https://example.invalid/api-v1.2.3.zip")').replace(
        f'sha256 "{sha}"', f'sha256("{sha}")').replace(
        'depends_on "cmake" => :build', 'depends_on("cmake" => :build)')
    parenthesized = source / "Formula/p/parenthesized.rb"
    parenthesized.parent.mkdir(parents=True, exist_ok=True)
    parenthesized.write_text(calls)
    opaque = calls.replace('desc("API")', 'desc("API # depends_on is text") # comment').replace(
        'depends_on("cmake" => :build)', 'depends_on("cmake" => :build) # comment')
    opaque = opaque.replace("  def install", (
        '  uses_from_macos("helper" => :build, since: :big_sur) # comment\n'
        '  head "https://example.invalid/head.git", branch: "main" # comment\n'
        '  resource "extra" do |value| # comment\n    unknown_resource_content\n  end\n'
        '  bottle do # comment\n    root_url("https://example.invalid/root") # comment\n'
        '    sha256 cellar: :any_skip_relocation, all: "' + sha + '" # comment\n  end\n'
        '  patch do # comment\n    url("https://example.invalid/patch") # comment\n'
        '    sha256("' + sha + '") # comment\n  end\n'
        '  test do |value| # comment\n    if(false)\n'
        '      depends_on("must_not_leak")\n    end\n  end\n  def install'))
    opaque_file = source / "Formula/o/opaque.rb"
    opaque_file.parent.mkdir(parents=True, exist_ok=True)
    opaque_file.write_text(opaque)
    for name, declaration in {
            "disabled_literal": 'disable!(date: "2020-01-01", because: :unsupported)',
            "deprecated_literal": 'deprecate!(date: "2020-01-01", because: :unmaintained)'}.items():
        file = source / "Formula" / name[0] / (name + ".rb")
        file.parent.mkdir(parents=True, exist_ok=True)
        file.write_text(calls.replace("  def install", '  ' + declaration + ' # comment\n  def install'))
    git(source, "init", "-q", "-b", "main")
    git(source, "add", ".")
    git(source, "commit", "-qm", "A literal formula")
    commit = git(source, "rev-parse", "HEAD")
    app = project(root / "tap client", PROGRAM)
    entry = call(app, "registry", "manage", "add", "tap", source, "--offline")
    check(entry["source"]["format"] == "homebrew" and entry["source"]["commit"] == commit,
          "failed to detect the tap")
    check(entry["indexes"]["tap"]["mode"] == "archive", "unnecessary checkout")
    info = call(app, "pkg", "info", "tap:libabc", "--offline")["package"]
    check(not info["homebrew"]["recipeExecuted"], "Ruby must not run")
    failure = call(app, "add", "tap:literal", "--offline", code=1)
    check(failure["error"]["code"] == "recipe", "a dynamic URL was accepted")
    for name in [*controls, *computed]:
        failure = call(app, "add", "tap:" + name, "--offline", code=1)
        check(failure["error"]["code"] == "recipe", f"wrong control-flow failure for {name}: {failure}")
        check(not (app / "cx.lock").exists(), "rejected control flow modified the lock")
    simple = call(app, "pkg", "info", "tap:parenthesized", "--offline")["package"]
    check(simple["source"]["sha256"] == sha and
          any(edge["name"] == "cmake" and edge["role"] == "build"
              for edge in simple["dependencies"]), "literal call parentheses changed the recipe")
    ignored = call(app, "pkg", "info", "tap:opaque", "--offline")["package"]
    check(ignored["description"] == "API # depends_on is text" and
          {edge["name"] for edge in ignored["dependencies"]} == {"cmake", "helper"},
          "an opaque block leaked declarations or literal comments were lost")
    check(ignored["source"]["patches"][0]["url"] == "https://example.invalid/patch" and
          ignored["homebrew"]["bottle"]["selected"]["url"].startswith("https://example.invalid/root/"),
          "literal bottle/patch declarations changed")
    for name, flag in (("disabled_literal", "disabled"), ("deprecated_literal", "deprecated")):
        status = call(app, "pkg", "info", "tap:" + name, "--offline")["package"]
        check(status["homebrew"][flag], "literal status keyword arguments were rejected")
    source.rename(root / "unavailable tap")
    preview = call(app, "add", "tap:libabc@1.2.3", "--offline", "--dry-run")
    check(not preview["applied"] and not (app / "cx.lock").exists(), "preview moved the lock")
    call(app, "add", "tap:libabc@1.2.3", "--offline")
    run(app, "42")
    check(not Path(marker).exists(), "a Formula hook ran")
    results["tap"] = {"snapshot": True, "dynamicUrlRejected": True,
                      "dynamicControlRejected": True, "literalParentheses": True,
                      "guardedDependenciesRejected": True, "computedBottlePatchRejected": True,
                      "opaqueBlockParameters": True, "comments": True,
                      "unknownDeclarationsRejected": True,
                      "literalKeywordArguments": True, "opaqueHeaderValidated": True,
                      "cellarValidated": True, "indentationValidated": True,
                      "rejectedDeclarations": len(controls) + len(computed)}

def online(root):
    app = project(root / "brew api", LOG)
    stats = call(app, "registry", "manage", "sync", "linuxbrew")
    count = stats["indexes"]["homebrew"]["packages"]
    check(count > 1000, "incomplete public catalog")
    hits = call(app, "pkg", "search", "spdlog", "--registry", "brew", "--offline")
    check(hits["packages"][0]["name"] == "spdlog", "missing public spdlog entry")
    call(app, "pkg", "info", "homebrew:spdlog", "--offline")
    api = call(app, "add", "linuxbrew:spdlog@1.17.0", "--direct", "--as", "log")["upstream"]
    tree = run(app, "CX 42")
    check(any(edge["to"] == "homebrew:fmt" and edge["from"] == "homebrew:spdlog"
              for edge in tree["edges"]), "fmt dependency missing")
    check(not call(app, "registry", "manage", "audit", "--offline")["alerts"], "offline audit failed")
    via = project(root / "real tap", LOG)
    call(via, "registry", "manage", "add", "tap", "https://github.com/Homebrew/homebrew-core.git",
         "--ref", PIN)
    git_records = call(via, "add", "tap:spdlog@1.17.0")["upstream"]
    run(via, "CX 42")
    for name in ("spdlog", "fmt"):
        record = git_records["tap:" + name]
        check(record["provenance"]["commit"] == PIN, "tap commit mismatch")
        if api["homebrew:" + name]["version"] == record["version"]:
            check(api["homebrew:" + name]["source"]["sha256"] == record["source"]["sha256"],
                  "Git and HTTPS selected different archives")
    bottled = project(root / "public bottle", MAGIC, '[adapters.colors]\nbottle="headers"\n')
    data = call(bottled, "add", "brew:magic_enum", "--as", "colors")["upstream"]["homebrew:magic_enum"]
    check(data["source"]["sha256"] == data["homebrew"]["bottle"]["selected"]["sha256"],
          "bottle digest mismatch")
    run(bottled, "green")
    call(bottled, "registry", "manage", "audit", "--offline")
    results["public"] = {"formulae": count, "tapCommit": PIN, "stdout": "CX 42",
                         "spdlog": api["homebrew:spdlog"]["version"],
                         "fmt": api["homebrew:fmt"]["version"],
                         "bottle": data["locator"], "bottleSha256": data["source"]["sha256"]}

with tempfile.TemporaryDirectory(dir=args.tmp, prefix="CX brew ") as tmp:
    temp = Path(tmp)
    local(temp)
    tap(temp)
    if args.live:
        online(temp)
results["passed"] = True
report = json.dumps(results, indent=2) + "\n"
if args.out:
    args.out.write_text(report)
print(report, end="")
