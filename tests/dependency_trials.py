#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exercise metadata triage, reviewed Git swaps, transitive registries and offline promotion."""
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
        raise RuntimeError(str(detail)[:1850])


def put(file, text):
    file.parent.mkdir(parents=True, exist_ok=True)
    file.write_bytes(text if isinstance(text, bytes) else text.encode("utf8"))
    return file


def inventory(folder):
    return {p.relative_to(folder).as_posix(): hashlib.sha256(p.read_bytes()).hexdigest()
            for p in folder.rglob("*") if p.is_file()}


def protected(root):
    manifests = {p.name: p.read_bytes() for p in root.glob("cx.*") if p.is_file()}
    return manifests, inventory(root / "src"), inventory(root / "tests"), inventory(root / ".cx/store")


def git(directory, *args):
    env = dict(os.environ, GIT_CONFIG_GLOBAL=os.devnull, GIT_CONFIG_NOSYSTEM="1",
               GIT_TERMINAL_PROMPT="0", GIT_ALLOW_PROTOCOL="file")
    r = subprocess.run(["git", "-c", "user.name=CX Fixture", "-c", "user.email=cx@example.invalid",
                        "-c", "core.autocrlf=false", *args], cwd=directory, env=env,
                       capture_output=True, timeout=60)
    check(r.returncode == 0, (args, r.stderr[-600:]))
    return r.stdout.decode().strip()


def commit(directory, label):
    if not (directory / ".git").exists():
        git(directory, "init", "--quiet", "-b", "main", "--template=")
    git(directory, "add", ".")
    git(directory, "commit", "-qm", label)
    git(directory, "tag", label)
    return git(directory, "rev-parse", "HEAD")


def library(directory, name, module, revision, expression, label, dependency=""):
    cfg = (f'[package]\nname="{name}"\nversion="{revision}.0.0"\nexports=["{module}"]\n'
           '[safety]\nmode="legacy"\n')
    code = f"export module {module};\n"
    if dependency:
        cfg += f'[dependencies]\n{dependency}="1.0.0"\n'
        code += f"import {dependency};\n"
    put(directory / "cx.toml", cfg)
    put(directory / "src/api.cppm", code + expression + "\n")
    return commit(directory, label)


def app(directory):
    put(directory / "cx.toml", '[package]\nname="viewer"\nexports=["viewer"]\n'
        '[safety]\nmode="legacy"\n')
    put(directory / "src/viewer.cppm",
        "export module viewer;\nimport colors;\nexport int sample(){return decode();}\n")
    put(directory / "tests/probe.cpp", "int main(){}\n")
    return directory


class Test:
    def __init__(self, args, folder):
        self.cx = args.cx.resolve(strict=True)
        self.trace = folder / "unexpected-git.log"
        self.count = 0
        self.reports = []
        self.verified = []
        self.valid = None
        if args.validate:
            from jsonschema import Draft202012Validator
            schema = Path(__file__).resolve().parents[1] / "schema/automation.schema.json"
            self.valid = Draft202012Validator(json.loads(schema.read_bytes()))

    def run(self, cwd, *args, status=0, git_allowed=False, record=True):
        env = dict(os.environ, GIT_CONFIG_GLOBAL=os.devnull, GIT_CONFIG_NOSYSTEM="1",
                   GIT_TERMINAL_PROMPT="0", GIT_ALLOW_PROTOCOL="file")
        for var in ["CX_SOURCE_ROOT", "CX_INDEX"]:
            env.pop(var, None)
        if not git_allowed:
            env["GIT_TRACE"] = str(self.trace)
        cmd = [self.cx, *args, "--offline", "--json"]
        if args[0] in ("scenario", "test", "change", "build"):
            cmd += ["-j", "1"]
        result = subprocess.run(cmd, cwd=cwd, env=env, capture_output=True, timeout=720)
        self.count += 1
        check(result.returncode == status,
              (args, result.returncode, result.stderr[-450:], result.stdout[-1250:]))
        check(not self.trace.exists(), "a locked trial contacted Git")
        data = json.loads(result.stdout)
        if record:
            if self.valid:
                e = next(self.valid.iter_errors(data), None)
                check(not e, (args, e.json_path, e.message[:740]) if e else "")
            self.reports.append(data)
        return data

    def refuse(self, cwd, *args, codes=("change",)):
        result = self.run(cwd, "evidence", "change", *args, status=1)
        check(result.get("error", {}).get("code") in codes, result)

    def pin(self, cwd, original=34):
        response = self.run(cwd, "evidence", "scenario", "pin", "red", "sample()", "--expect", "42",
                            "--sandbox", status=1, record=False)
        check(response["actual"] == original and response["status"] == "failed", response)


def direct(test, root):
    library_dir = root / "lib"
    # The last two decoders have the same C++ type. Only the selected red
    # sample distinguishes an RGBA interpretation from a BGRA interpretation.
    def decoder(rev, component, tag):
        body = f"export int decode(int r,int g,int b,int a){{return {component};}}"
        return library(library_dir, "colors", "colors", rev, body, tag)
    before = decoder(1, "34", "old")
    after = decoder(2, "r", "good")
    decoder(3, "b", "swapped")
    project = app(root / "viewer")
    put(project / "src/viewer.cppm", "export module viewer;\nimport colors;\n"
        "export int sample(){return decode(42,19,7,255);}\n")
    test.run(project, "add", "colors", "--git", "../lib", "--ref", "old", "--as", "codec",
             git_allowed=True)
    test.pin(project)
    untouched = protected(project)
    good, bad = "codec=git@good", "codec=git@swapped"
    saved = test.run(project, "evidence", "change", "save", "release", "--locked", "--scenario", "red",
                     "--dependency", good, "--dependency", bad, git_allowed=True)
    check(saved["options"]["sandbox"] and untouched == protected(project), "save changed the viewer")
    chosen = saved["dependencyCandidates"][good]
    check(chosen["before"]["commit"] == before and chosen["after"]["commit"] == after and
          chosen["before"]["version"] == "1.0.0" and chosen["after"]["version"] == "2.0.0" and
          chosen["role"] == "dependencies" and chosen["behavior"] == "not-run", chosen)
    check(test.run(project, "evidence", "change", "show", "release") == saved, "show did not preserve choices")
    check(len(chosen["sourceIds"]) == 1, chosen)
    auth = ["release", "--require-id", saved["id"]]
    library_dir.rename(root / "gone")
    for request in ("codec=colors@2.0.0", "codec=team:replacement"):
        test.refuse(project, "save", "implicit", "--locked", "--dependency", request)
        check(not (project / ".cx/changes/implicit").exists(), "a failed save leaked a proposal")
    test.refuse(project, "evidence", "compare", *auth, "--dependency", "codec=git@old")
    test.refuse(project, "evidence", "compare", *auth, "--dependency", good, "--allow-tools", codes=("arguments",))
    test.refuse(project, "evidence", "compare", *auth, "--dependency", good, "--overlay", "forbidden",
                codes=("arguments",))
    test.refuse(project, "apply", "release", "--dependency", good, codes=("arguments",))
    test.refuse(project, "apply", "release", "--dependency", good, "--require-id", "0" * 64,
                codes=("integrity",))
    check(untouched == protected(project), "selection guards wrote project inputs")
    test.verified.append("only-authorized-immutable-candidates")
    print("Passed candidate selection guards", flush=True)

    staged = project / ".cx/changes/release" / f"choice-{chosen['slot']}"
    store = staged / ".cx/store"
    source_id = chosen["after"]["sourceSha256"]
    for file in (staged / "candidate.toml", staged / "cx.lock",
                 store / source_id / "src/api.cppm"):
        data = file.read_bytes()
        file.write_bytes(data + b"\n")
        test.refuse(project, "apply", *auth, "--dependency", good, codes=("integrity",))
        check(untouched == protected(project), f"tampering {file} reached destination")
        file.write_bytes(data)
    check(not list(staged.parent.glob("review-*.json")), "tampered trial reached evaluation")
    test.verified.append("tampered-source-manifest-and-lock")
    print("Passed candidate integrity checks", flush=True)

    page = root / "summary.html"
    result = test.run(project, "evidence", "change", "compare", *auth, "--all-dependencies", "--out", page,
                      status=1)
    check(source_id in page.read_text(encoding="utf8"), "HTML omitted the reviewed digest")
    choices = {r["name"]: r for r in result["candidates"]}
    check(choices[bad]["status"] == "rejected" and
          choices[bad]["scenarios"]["red"]["after"]["actual"] == 7 and
          choices[bad]["dependency"]["behavior"] == "failed", choices[bad])
    check(choices[good]["status"] == "eligible" and
          choices[good]["scenarios"]["red"]["after"]["actual"] == 42 and
          choices[good]["dependency"]["behavior"] == "passed", choices[good])
    scope = choices[good]["dependency"]["coverage"]
    check(scope["before"] == scope["after"] == scope["shared"] == ["scenario/red"] and
          scope["runtimePath"] == "unverified", scope)
    check(untouched == protected(project), "comparison installed a candidate")
    test.verified.append("absent-repository-and-wrong-behavior")
    print("Passed offline Git comparison", flush=True)

    damaged = project / ".cx/store" / source_id
    put(damaged / "cx.toml", "corrupt\n")
    invalid = protected(project)
    test.refuse(project, "apply", *auth, "--dependency", good,
                codes=("integrity",))
    check(protected(project) == invalid, "a damaged cache was partially overwritten")
    shutil.rmtree(damaged)
    applied = test.run(project, "evidence", "change", "apply", *auth, "--dependency", good)
    check(applied["applied"] and applied["appliedScenarios"]["red"]["after"]["actual"] == 42,
          applied.get("appliedScenarios"))
    check(applied["appliedCoverage"] == scope, "coverage changed during installation")
    check((project / "cx.toml").read_bytes() == (staged / "candidate.toml").read_bytes() and
          (project / "cx.lock").read_bytes() == (staged / "cx.lock").read_bytes(),
          "different manifest or lock was promoted")
    check((project / ".cx/store" / source_id).is_dir(), "missing verified source")
    check(not (project / ".cx/store" / saved["dependencyCandidates"][bad]["after"]
               ["sourceSha256"]).exists(), "installed an unselected candidate")
    replay = test.run(project, "evidence", "scenario", "replay", "red", "--sandbox", "--locked", record=False)
    check(replay["actual"] == 42, replay)
    test.verified.append("damaged-store-guard-and-locked-offline-apply")
    print("Passed selected source promotion", flush=True)


def catalog(test, root):
    base = root / "old"
    replacement = root / "replacement"
    shade = root / "shade"
    library(base, "colors", "colors", 1, "export int decode(){return 34;}", "old")
    first = library(shade, "shade", "shade", 1, "export int color_value(){return 42;}", "lib")
    second = library(replacement, "replacement", "colors", 2,
                     "export int decode(){return color_value();}", "release", "shade")
    project = app(root / "consumer")
    team = root / "team"
    test.run(project, "registry", "manage", "init", team, "--name", "team", git_allowed=True)
    for path, ref in ((shade, "lib"), (replacement, "release")):
        test.run(project, "registry", "manage", "link", path, "--index-dir", team, "--owner", "alice",
                 "--ref", ref, git_allowed=True)
    catalog_commit = commit(team, "registry")
    test.run(project, "registry", "manage", "add", "team", "../team", "--ref", "main", git_allowed=True)
    fragment = put(project / "cx.dependencies.toml", '[dependencies]\n'
                   'codec = { git = "../old", package = "colors", ref = "old" } # keep this\n')
    test.run(project, "evidence", "scenario", "pin", "red", "sample()", "--expect", "42", "--sandbox",
             status=1, git_allowed=True, record=False)
    # A query for a declared module does not require guessing a package name.
    criteria = ["--provides", "colors", "--for-dependency", "codec"]
    response = test.run(project, "pkg", "search", *criteria, "--registry", "team", git_allowed=True)
    check(response["matches"] == 1 and response["review"]["conflictingExports"] == 1, response)
    row = response["packages"][0]
    check(row["name"] == "replacement" and row["review"]["exportsStatus"] == "declared", row)
    candidate = row["review"]["alternative"]
    check(candidate == "codec=team:replacement@2.0.0" and row["review"]["behavior"] == "not-run", row)
    info = test.run(project, "pkg", "info", "team:replacement@2.0.0", *criteria, git_allowed=True)
    check(info["review"]["alternative"] == candidate and
          info["review"]["targetVerification"] == "not-run", info)
    mismatch = test.run(project, "pkg", "info", "team:shade", *criteria, git_allowed=True)
    check(mismatch["review"]["exportsStatus"] == "conflict" and
          mismatch["review"]["alternative"] is None, mismatch)
    # Incomplete catalogs remain visible, including providers with no module metadata.
    directory = root / "local-index"
    put(directory / "cx-index/index.json", (team / "index.json").read_bytes())
    put(directory / "xmake/index.json",
        '{"packages":[{"name":"replacement","latest_version":"2.0.0"}]}')
    partial = test.run(project, "pkg", "search", "replacement", "--index-dir", directory, *criteria)
    check(len(partial["errors"]) >= 1 and partial["review"]["incomplete"] and
          partial["review"]["unknownExports"] == 1 and partial["review"]["sourceErrors"] ==
          len(partial["errors"]) and partial["packages"][0]["registry"] == "cx-index", partial)
    check(partial["packages"][1]["review"]["exportsStatus"] == "unknown", partial)
    only = test.run(project, "pkg", "search", "replacement", "--index-dir", directory, *criteria,
                    "--limit", "1")
    check(only["review"]["truncated"] and only["matches"] == 2, only)
    test.verified.append("metadata-requirements-partial-sources-and-unknowns")
    print("Passed catalog triage", flush=True)

    previous = protected(project)
    saved = test.run(project, "evidence", "change", "save", "upgrade", "--scenario", "red",
                     "--dependency", candidate, git_allowed=True)
    check(previous == protected(project), "registry trial edited the original packages")
    evidence = saved["dependencyCandidates"][candidate]
    check(evidence["manifest"] == "cx.dependencies.toml" and
          set(evidence["changes"]) == {"git:colors", "team:replacement", "team:shade"}, evidence)
    check(evidence["after"]["commit"] == catalog_commit and
          evidence["after"]["sourceCommit"] == second and
          evidence["changes"]["team:shade"]["after"]["sourceCommit"] == first, evidence)
    for repository in (team, base, replacement, shade):
        repository.rename(repository.with_name(repository.name + "-moved"))
    auth = ["upgrade", "--require-id", saved["id"], "--dependency", candidate]
    test.refuse(project, "evidence", "compare", "upgrade", "--dependency", "codec=cx-index:replacement@2.0.0")
    result = test.run(project, "evidence", "change", "compare", *auth)
    check(result["candidates"][0]["status"] == "eligible", result)
    check(previous == protected(project), "comparison modified the source project")
    test.verified.append("reviewed-transitive-closure-without-registries")
    print("Passed transitive registry evaluation", flush=True)
    original = fragment.read_bytes()
    fragment.write_bytes(original + b"\n# concurrent edit\n")
    edited = protected(project)
    test.refuse(project, "apply", *auth)
    check(edited == protected(project), "concurrent edits or package store were overwritten")
    fragment.write_bytes(original)
    result = test.run(project, "evidence", "change", "apply", *auth)
    check(result["applied"] and result["appliedScenarios"]["red"]["after"]["actual"] == 42,
          result.get("appliedScenarios"))
    check("# keep this" in fragment.read_text() and "team:replacement@2.0.0" in fragment.read_text(),
          fragment.read_text())
    check((project / "cx.toml").read_bytes() == previous[0]["cx.toml"], "wrong manifest edited")
    final = test.run(project, "evidence", "scenario", "replay", "red", "--locked", "--sandbox", record=False)
    check(final["actual"] == 42, final)
    test.verified.append("original-fragment-and-concurrent-edit-guard")
    print("Passed reviewed transitive promotion", flush=True)


def headers(test, root):
    mirror, project = root / "mirror", root / "viewer"
    formulas = []
    for name, value in (("oldcolors", 34), ("newcolors", 42)):
        payload = io.BytesIO()
        with zipfile.ZipFile(payload, "w") as archive:
            archive.writestr(f"{name}/include/pixel.hpp", f"inline int red(){{return {value};}}\n")
        digest = hashlib.sha256(payload.getvalue()).hexdigest()
        put(mirror / "archives" / digest, payload.getvalue())
        formulas.append({"name": name, "tap": "homebrew/core", "versions": {"stable": "1.2.3"},
                         "urls": {"stable": {"url": f"https://example.invalid/{name}.zip",
                                             "checksum": digest}}})
    put(mirror / "formula.json", json.dumps(formulas))
    put(project / "cx.toml", '[package]\nname="viewer"\n[safety]\nmode="legacy"\n')
    put(project / "tests/uses.cpp", '#include <pixel.hpp>\nint main(){return red()!=42;}\n')
    put(project / "tests/idle.cpp", "int main(){}\n")
    put(project / "src/unrelated.cppm",
        'module;\n#include <pixel.hpp>\nexport module unrelated;\nexport int other(){return red();}\n')
    test.run(project, "add", "linuxbrew:oldcolors@1.2.3", "--as", "codec", "--index-dir", mirror)
    before = protected(project)
    choice = "codec=homebrew:newcolors@1.2.3"
    for label in ("idle", "uses"):
        saved = test.run(project, "evidence", "change", "save", label, "--dependency", choice, "--filter", label,
                         "--index-dir", mirror, "--locked")
        check(saved["dependencyCandidates"][choice]["after"]["provider"] == "homebrew", saved)
    mirror.rename(root / "removed")
    skipped = test.run(project, "evidence", "change", "show", "idle")
    refused = test.run(project, "evidence", "change", "apply", "idle", "--dependency", choice,
                       "--require-id", skipped["id"], status=1)
    row = refused["candidates"][0]
    check(row["status"] == "not-run" and row["testStatus"] == "passed" and not refused["applied"]
          and row["dependency"]["behavior"] == "insufficient" and
          row["dependency"]["coverage"]["shared"] == [], row)
    check(before == protected(project), "an unrelated passing test authorized a dependency swap")
    test.verified.append("unrelated-test-and-scanned-only-header-ineligible")
    selected = test.run(project, "evidence", "change", "compare", "uses", "--dependency", choice,
                        "--require-id", saved["id"])
    clear = selected["candidates"][0]
    check(clear["dependency"]["coverage"]["shared"] == ["test/viewer/uses"] and
          clear["cases"]["viewer/uses"]["baselineStatus"] == "failed" and
          clear["cases"]["viewer/uses"]["status"] == "passed", clear)
    check(before == protected(project), "the header comparison edited the consumer")
    test.verified.append("reviewed-header-includes-scope")
    print("Passed isolated Homebrew headers and unused dependency checks", flush=True)


def decisions(data):
    """Portable decisions only. Ignore times, host paths, source commits and compiler identities."""
    result = [(data.get("format"), data.get("error", {}).get("code"),
               data.get("exitCode"), data.get("ok"), data.get("applied"))]
    if "review" in data:
        result.append((data["review"], data.get("matches"),
                       [(p["registry"], p["name"], p["review"]) for p in data.get("packages", [])]))
    for proposal in data.get("dependencyCandidates", {}).values():
        result.append((proposal["request"], proposal["alias"], proposal["role"],
                       proposal["manifest"], sorted(proposal["changes"]),
                       [(proposal[key]["package"], proposal[key]["version"])
                        for key in ("before", "after")]))
    for row in data.get("candidates", []):
        result.append((row["name"], row["status"], row["testStatus"], row["exitCode"],
                       row["protected"], row["changed"], row["dependency"]["coverage"],
                       row["dependency"]["behavior"],
                       {key: (v["baselineStatus"], v["status"]) for key, v in row["cases"].items()},
                       {key: (v["baselineStatus"], v["status"], v["expected"],
                              v["before"].get("actual"), v["after"].get("actual"))
                        for key, v in row["scenarios"].items()}))
    return result


def compare(reports, other):
    check(len(reports) == len(other), ("response counts", len(reports), len(other)))
    for i, (current, previous) in enumerate(zip(reports, other)):
        left, right = decisions(current), decisions(previous)
        check(left == right, ("decision changed", i, left, right))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", type=Path, required=True)
    parser.add_argument("--tmp", type=Path, required=True)
    parser.add_argument("--out", type=Path)
    parser.add_argument("--responses", type=Path)
    parser.add_argument("--validate", action="store_true")
    parser.add_argument("--against", type=Path, help="compare decisions to a --responses recording")
    args = parser.parse_args()
    args.tmp.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=args.tmp, prefix="dependency trials ") as tmp:
        root = Path(tmp)
        test = Test(args, root)
        headers(test, root / "headers")
        direct(test, root / "direct")
        catalog(test, root / "catalog")
    summary = {"format": "cx-dependency-trials/1", "os": os.name, "calls": test.count,
               "reports": len(test.reports), "verified": test.verified}
    if args.against:
        compare(test.reports, json.loads(args.against.read_bytes()))
    if args.out:
        args.out.write_text(json.dumps(summary, indent=2) + "\n", encoding="utf8")
    if args.responses:
        args.responses.write_text(json.dumps(test.reports), encoding="utf8")
    print(f"Passed {test.count} commands and {len(test.reports)} dependency responses on {os.name}")


if __name__ == "__main__":
    main()
