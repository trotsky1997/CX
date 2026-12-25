#!/usr/bin/env python3
"""Exercise the CX safety policy through the real CX and CXC command line on each host."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def exercise(args, root, results):
    cx = args.cx.resolve(strict=True)
    environment = {k: v for k, v in os.environ.items() if not k.startswith("CX_")}
    environment.update(CX_SDK_STORE=str(root / "sdk"), CX_TARGET_STORE=str(root / "targets"),
                       NO_COLOR="1", PYTHONDONTWRITEBYTECODE="1")
    if args.cxc:
        environment["CX_CXC"] = str(args.cxc.resolve(strict=True))
    if args.schema:
        from jsonschema import Draft202012Validator
        validator = Draft202012Validator(json.loads((ROOT / "schema/automation.schema.json").read_bytes()))

    def call(*cmd, status=0, code=None, work=None):
        cwd = work or project
        p = subprocess.run([cx, "--json", *cmd], cwd=cwd, env=environment,
                           capture_output=True, timeout=390)
        summary = (cmd, p.returncode, p.stdout[-810:], p.stderr[-600:])
        if p.returncode != status:
            raise RuntimeError(summary)
        try:
            obj = json.loads(p.stdout)
        except ValueError as error:
            raise RuntimeError(summary) from error
        if args.schema:
            validator.validate(obj)
        codes = {d.get("code") for d in obj.get("diagnostics", [])}
        if code and code not in codes:
            raise RuntimeError((code, summary, obj.get("diagnostics", [])[:5]))
        results.append(dict(case=len(results) + 1, command=cmd[0], exitCode=p.returncode,
                            format=obj.get("format"), codes=sorted(c for c in codes if c)))
        print(f"{len(results):02}: {cmd[0]} {p.returncode} {obj.get('format')} {codes}", flush=True)
        return obj

    def check_editor_db(base, count):
        entries = json.loads((base / ".cx/compile_commands.json").read_bytes())
        assert len(entries) == count, entries
        for entry in entries:
            assert "-fcx-safety=strict" in entry["arguments"]
            assert not any(a.startswith("-fcx-safety-report=") for a in entry["arguments"])

    project = root / "example"
    data = call("inspect", "safety", "explain", "CX2003", work=root)
    assert data["category"] == "lifetime" and data["suggestions"]
    call("inspect", "safety", "explain", "CX0000", status=1, code="arguments", work=root)
    call("new", "example", "--strict", work=root)
    manifest = project / "cx.toml"
    main = project / "src/main.cpp"
    initial = manifest.read_text(encoding="utf-8")
    assert 'mode = "strict"' in initial
    call("check", "--compiler", "gcc", status=1, code="safety")
    call("build", "--compiler", "clang", status=1, code="safety")
    call("new", "verified", "--safety", "verified", work=root)
    assert 'mode = "verified"' in (root / "verified/cx.toml").read_text(encoding="utf-8")
    call("new", "old", "--safety", "legacy", work=root)
    call("new", "broken", "--safety", "legacy", "--strict", work=root, status=1, code="safety")
    assert not (root / "broken").exists()
    if args.old:
        message = call("check", code="safety", status=1)
        assert "cxc.safety.v1" in message["error"]["message"]
        return
    assert "Hello, example!" in call("run")["stdout"]
    call("check", "--portable")
    call("check", "--verified")
    call("build", "--strict", "--release")
    main.write_text("int load(int*p){return *p;}\nint main(){return 0;}\n")
    row = call("check", code="CX1003", status=1)["diagnostics"][0]
    assert row["category"] == "pointer_deref" and row["use"]["line"] == 1 and row["suggestions"]
    call("build", "--release", status=1, code="CX1003")
    call("run", status=1, code="CX1003")
    call("test", status=1, code="CX1003")
    standalone = root / "isolated.cpp"
    standalone.write_text(main.read_text())
    call("check", "--strict", standalone.name, work=root, code="CX1003", status=1)
    call("run", "--strict", standalone.name, work=root, code="CX1003", status=1)

    def source(value):
        main.write_text(value, encoding="utf-8")

    source("#include <vector>\nint main(){\nstd::vector<int> v{3};\n"
           "auto& b = v[0];\nv.push_back(9);\nreturn b;\n}\n")
    report = call("inspect", "safety", "report", status=1, code="CX2003")
    bad = next(d for d in report["diagnostics"] if d.get("code") == "CX2003")
    assert [bad[k]["line"] for k in ("origin", "invalidation", "use")] == [4, 5, 6], bad
    assert not report["ok"] and not report["completeMemorySafetyProof"]
    source("int add(int a,int b){return a+b;}\nint main(){return 0;}\n")
    call("check")
    call("check", "--portable", status=1, code="CX3008")
    source("#include <cx/safety.hpp>\nint add(int a,int b){return cx::checked_add(a,b);}\n"
           "int main(){return add(1,2)==3 ? 0:1;}\n")
    call("run", "--portable")

    # Count each portable obligation only once, regardless of fixed-point revisits.
    source("""#include <vector>
int sample(const std::vector<int>& v, unsigned i, int x, int y) {
    if (i < 100 && v.size() >= 200 && y > 0 && y < 32) {
        int s = v[2*i+1];
        return (s / y) ^ (x >> y) ^ (y*2);
    }
    return 0;
}
int main(){return 0;}
""")
    proof = call("inspect", "safety", "report", "--portable")["portableChecks"]
    assert proof["total"] == 4 and proof["translationUnits"] == 1 and proof["omitted"] == 0, proof
    assert {e["operation"] for e in proof["examples"]} == {"bounds", "division", "shift", "arithmetic"}
    assert all(e["use"]["line"] in (4, 5) and e["package"] for e in proof["examples"])
    call("build", "--release", "--portable")
    # The compiler retains at most 32 examples per unit and the CLI retains
    # 64 per project. Counts include every verified operation, once.
    extras = [main.with_name("more" + str(n) + ".cpp") for n in range(2)]
    for unit, path in enumerate(extras):
        path.write_text("".join(f"int ascending_{unit}_{i}(int x){{return x<10 ? x+1 : x;}}\n"
                                for i in range(36)), encoding="utf-8")
    combined = call("inspect", "safety", "report", "--portable")["portableChecks"]
    assert combined["translationUnits"] == 3 and combined["arithmetic"] == 73, combined
    assert combined["total"] == 76 and combined["omitted"] == 12 and len(combined["examples"]) == 64
    for path in extras:
        path.unlink()
    source("#include <vector>\nint main(){std::vector<int> x{4};unsigned i=0;\n"
           "if(i>=x.size())return 0;x.clear();return x[i];}\n")
    call("inspect", "safety", "report", "--portable", status=1, code="CX3003")
    source("#include <array>\nint main(){std::array<int,4> a;a[0]=1;return a[2];}\n")
    call("check", status=1, code="CX2007")
    source("#include <ranges>\n#include <vector>\nauto f(){std::vector<int> a{1};return a|std::views::take(1);}\n"
           "int main(){return 0;}\n")
    call("check", status=1, code="CX2004")
    source("#include <functional>\nstd::function<int()> f(){int a=2;return [&]{return a;};}\n"
           "int main(){return 0;}\n")
    call("check", status=1, code="CX2006")

    # A region is the exact compiler-recorded scope with its complete source file.
    approved = """int load(int* p) {
    // SAFETY: the caller supplies live storage for this call.
    [[cx::unsafe("pointer_deref")]] {
        return *p;
    }
}
int main(){int x=0;return load(&x);}
"""
    source(approved)
    policy = (initial + 'unsafe="categorized"\noverflow="checked"\nlifetime="enforced"\n'
              'bounds="checked"\n[safety.audit]\nmax_unsafe_blocks=1\n'
              'require_safety_comment=true\ndeny_new_unsafe=true\ndeny_unreviewed_unsafe=true\n')
    manifest.write_text(policy)
    report = call("inspect", "safety", "report", status=1, code="CX1107")
    assert report["complete"] and report["unsafeBlocks"] == 1 and report["unsafeFunctions"] == 0
    assert report["translationUnits"] == 1 and report["functions"] >= 2
    check_editor_db(project, 1)
    assert any(r.get("code") == "CX1108" for r in report["diagnostics"])
    region = report["regions"][0]
    assert region["category"] == "pointer_deref" and region["comment"].startswith("the caller")
    assert not region["approved"] and not region["baseline"]
    call("build", status=1, code="CX1108")

    region["approved"] = True
    reviewed = root / "protected.json"
    original = json.dumps(report, indent=2).encode()
    reviewed.write_bytes(original)
    digest = hashlib.sha256(original).hexdigest()
    audit_args = ["--baseline", str(reviewed), "--baseline-sha256", digest]
    build_args = ["--safety-baseline", str(reviewed), "--safety-baseline-sha256", digest]
    valid = call("inspect", "safety", "audit", *audit_args)
    assert valid["ok"] and valid["regions"][0]["approved"]
    assert valid["regions"][0]["baseline"]
    call("run", *build_args)
    reviewed.write_bytes(original + b"\n")
    call("inspect", "safety", "audit", *audit_args, status=1, code="safety")
    reviewed.write_bytes(original)
    source(approved.replace("return *p;", "return *p+1;"))
    call("check", *build_args, status=1, code="CX1107")
    source(approved.replace("SAFETY:", "NOTE:"))
    call("run", *build_args, status=1, code="CX1106")
    source(approved)
    manifest.write_text(policy.replace("max_unsafe_blocks=1", "max_unsafe_blocks=0"))
    call("inspect", "safety", "audit", *audit_args, status=1, code="CX1105")
    manifest.write_text(initial.replace("strict", "legacy"))
    call("build", *build_args, status=1, code="CX1109")
    manifest.write_text(initial)
    call("check", "--verified", status=1, code="CX1100")
    source(approved.replace("pointer_deref", "allocation"))
    call("check", status=1, code="CX1003")
    source("int main(){[[cx::unsafe]]{int x;return x;}}\n")
    call("check", status=1, code="CX2007")

    # A legacy object must never be reused for a strict request.
    manifest.write_text(initial.replace("strict", "legacy"))
    source("int get(int*p){return *p;}\nint main(){int x=0;return get(&x);}\n")
    call("build")
    call("build", "--strict", status=1, code="CX1003")
    manifest.write_text(initial)
    call("build", status=1, code="CX1003")
    # Native translation units and modules must both pass the same frontend checks.
    manifest.write_text(initial + '\n[native]\nkind="app"\nsources=["src/main.cpp"]\n')
    call("build", status=1, code="CX1003")
    source(approved)
    native = call("inspect", "safety", "audit")
    assert native["unsafeBlocks"] == 1 and native["translationUnits"] == 1
    call("run")
    # A shared prefix is its own frontend job. Neither consumer should
    # overwrite its report or cause a grant to be counted a second time.
    for modular in ("false", "true"):
        directory = root / ("header-" + modular)
        directory.mkdir()
        recipe = ('[package]\nname="shared"\ncpp=29\n[safety]\nmode="strict"\n'
                  '[safety.audit]\nmax_unsafe_blocks=0\n'
                  '[native]\nkind="app"\nmodules=' + modular + '\n'
                  'sources=["a.cpp","b.cpp"]\n[native.precompile]\nheaders=["shared.hpp"]\n')
        shared = directory / "shared.hpp"
        (directory / "cx.toml").write_text(recipe)
        (directory / "a.cpp").write_text('int other(); int main(){return get()!=other();}\n')
        (directory / "b.cpp").write_text('int other(){return get();}\n')
        shared.write_text('inline int get(){int x=42; int* p=&x;\n'
                          '[[cx::unsafe("pointer_deref")]] {\n'
                          '// SAFETY: p points to the live local x.\nreturn *p;}}\n')
        denied = call("inspect", "safety", "report", work=directory, status=1, code="CX1105")
        assert denied["complete"] and denied["translationUnits"] == 3, denied
        check_editor_db(directory, 2)
        assert denied["unsafeBlocks"] == 1 and denied["regions"][0]["start"]["file"] == "shared.hpp"
        assert denied["regions"][0]["comment"] == "p points to the live local x."
        call("build", "--release", work=directory, status=1, code="CX1105")
        (directory / "cx.toml").write_text(recipe.replace("blocks=0", "blocks=1"))
        approved_shared = call("inspect", "safety", "audit", work=directory)
        assert approved_shared["unsafeBlocks"] == 1 and approved_shared["complete"]
        call("run", "--release", work=directory)
        shared.write_text('inline int get(){int x=42; int* p=&x; return *p;}\n')
        unsafe = call("inspect", "safety", "report", work=directory, status=1, code="CX1003")
        assert not unsafe["complete"]
    cdir = root / "csource"
    cdir.mkdir()
    (cdir / "oops.c").write_text("int main(void){return 0;}\n")
    for standard in (11, 17, 23):
        (cdir / "cx.toml").write_text(
            '[package]\nname="csource"\n[safety]\nmode="strict"\n'
            '[native]\nkind="app"\nsources=["oops.c"]\ngnu-c=true\n'
            f'c-standard={standard}\n')
        call("build", work=cdir, code="safety", status=1)
    call("new", "many", "--workspace", "--strict", work=root)
    workspace = root / "many"
    call("run", work=workspace)
    call("test", "--workspace", work=workspace)
    dep = workspace / "packages/core/cx.toml"
    dep.write_text(dep.read_text().replace('mode = "strict"', 'mode = "legacy"'))
    call("check", "--verified", work=workspace, status=1, code="safety")
    call("check", work=workspace, status=1, code="CX1011")
    app = workspace / "apps/app/cx.toml"
    app.write_text(app.read_text() + '\n[safety.dependencies.core]\nmode="strict"\n')
    call("check", work=workspace, status=1, code="safety")
    # Check that --safe cannot be paired with an arbitrary edit set.
    call("fix", "--safe", "--checks=*", work=project, status=1, code="fix")

    call("new", "fresh", "--lib", work=root)
    fresh = root / "fresh"
    lib = fresh / "cx.toml"
    assert 'mode = "strict"' in lib.read_text()
    assert call("test", work=fresh)["passed"] == 1
    call("check", "--deny-warnings", work=fresh)
    call("fmt", "--check", work=fresh)
    call("lint", work=fresh)
    call("fix", "--safe", "--preview", work=fresh)
    call("inspect", "ast", work=fresh)
    call("doc", "--test", work=fresh)
    call("evidence", "verify", work=fresh)
    ci = call("ci", "--lint", work=fresh)
    assert ci["checked"]["semanticSafety"] and not ci["safety"]["completeMemorySafetyProof"]
    assert ci["safety"]["rules"]["fresh"]["mode"] == "strict"
    audit = call("inspect", "safety", "audit", work=fresh)
    assert audit["translationUnits"] >= 2 and audit["ok"]
    guard = root / "externally-protected.json"
    guard.write_bytes(json.dumps(audit).encode())
    expected = hashlib.sha256(guard.read_bytes()).hexdigest()
    guard_args = ["--safety-baseline", str(guard), "--safety-baseline-sha256", expected]
    bundle = root / "ci-with-review"
    guarded = call("ci", "--out", str(bundle), "--lint", *guard_args, work=fresh)
    assert guarded["safety"]["reviewSha256"] == expected
    assert guarded["checked"]["pinnedSafetyReview"] and guard.name not in json.dumps(guarded)
    call("evidence", "verify", *guard_args, work=fresh)
    weakened = call("ci", "--since", str(bundle), work=fresh, status=1)
    assert weakened["stages"]["weakened/safety"] and "build" not in weakened["stages"]
    guard.write_bytes(guard.read_bytes() + b" ")
    mismatch = call("ci", *guard_args, work=fresh, status=1)
    assert mismatch["stages"]["error/safety"] and "build" not in mismatch["stages"]
    bundle = root / "ci-with-verified"
    verified = call("ci", "--verified", "--out", str(bundle), work=fresh)
    assert verified["safety"]["modes"]["fresh"] == "verified"
    weakened = call("ci", "--since", str(bundle), work=fresh, status=1)
    assert weakened["stages"]["weakened/safety"] and "test" not in weakened["stages"]
    assert call("inspect", "safety", "explain", "CX3009", work=fresh)["category"] == "arithmetic"
    test = fresh / "tests/answer.cpp"
    test.write_text("int main(){int x=0; int*p=&x; [[cx::unsafe]] {return *p;}}\n")
    lib.write_text(lib.read_text() + "\n[safety.audit]\nmax_unsafe_blocks=0\n")
    call("inspect", "safety", "audit", work=fresh, status=1, code="CX1105")
    call("test", work=fresh, status=1, code="CX1105")
    test.write_text("int main(){int x=0; int*p=&x; return *p;}\n")
    call("inspect", "safety", "report", work=fresh, status=1, code="CX1003")
    call("test", work=fresh, status=1, code="CX1003")
    test.write_text("int main(){return 0;}\n")
    call("test", work=fresh)

    # A verifier cannot accept unverified development dependencies either.
    dep.write_text(dep.read_text().replace('mode = "legacy"', 'mode = "strict"'))
    app.write_text(app.read_text().split("[dependencies]")[0] +
                   '\n[dev-dependencies]\ncore="workspace"\n[safety]\nmode="verified"\n')
    (workspace / "apps/app/src/main.cpp").write_text("int main(){return 0;}\n")
    call("build", work=workspace)
    call("test", work=workspace, status=1, code="safety")
    call("inspect", "safety", "report", work=workspace, status=1, code="safety")
    app.write_text(app.read_text().replace('mode="verified"', 'mode="strict"'))
    tests = workspace / "apps/app/tests"
    tests.mkdir(exist_ok=True)
    (tests / "dev.cpp").write_text("int main(){return 0;}\n")
    review = call("inspect", "safety", "audit", work=workspace)
    assert review["buildPolicySha256"] != review["policySha256"]
    reviewed.write_bytes(json.dumps(review).encode())
    args_for_both = ["--safety-baseline", str(reviewed)]
    call("build", *args_for_both, work=workspace)
    call("test", *args_for_both, work=workspace)
    dep.write_text(dep.read_text().replace('mode = "strict"', 'mode = "legacy"'))
    call("test", *args_for_both, work=workspace, status=1, code="CX1109")

    call("new", "stdmodule", work=root)
    example = root / "stdmodule"
    (example / "src/main.cpp").write_text(
        'import std;\nint main(){std::vector<int> v{1,2,3};for(int n:v)std::println("{}",n);}\n')
    assert call("run", work=example)["stdout"].splitlines() == ["1", "2", "3"]
    known = call("inspect", "safety", "explain", "CX3010", work=example)
    assert known["category"] == "control_flow"
    (example / "src/main.cpp").write_text("int f(bool b){if(b)return 1;} int main(){}\n")
    call("check", work=example, status=1, code="CX3010")


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--cx", type=Path, required=True)
    p.add_argument("--cxc", type=Path)
    p.add_argument("--tmp", type=Path, required=True)
    p.add_argument("--json", type=Path)
    p.add_argument("--old", action="store_true", help="Run just the older SDK rejection checks")
    p.add_argument("--schema", action="store_true")
    args = p.parse_args()
    args.tmp.mkdir(parents=True, exist_ok=True)
    results = []
    with tempfile.TemporaryDirectory(dir=args.tmp.resolve(), prefix="CX strict paths ") as tmp:
        exercise(args, Path(tmp), results)
    if args.json:
        args.json.write_text(json.dumps(dict(format="cx-safety-tests/1", schema=1, platform=os.name,
                                             checks=len(results), cases=results), indent=2) + "\n")
    print(len(results), "CX safety calls passed")


if __name__ == "__main__":
    main()
