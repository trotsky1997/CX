#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Black-box review of fixed calls, external samples and independent tests."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


def check(condition, message):
    if not condition:
        raise RuntimeError(str(message)[:1800])


def put(filename, data):
    filename.parent.mkdir(parents=True, exist_ok=True)
    filename.write_bytes(data if isinstance(data, bytes) else data.encode("utf8"))
    return filename


def overlay(file, **data):
    return put(file, json.dumps(data))


def inventory(directory):
    return {str(p.relative_to(directory)): hashlib.sha256(p.read_bytes()).hexdigest()
            for p in directory.rglob("*") if p.is_file()}


class Test:
    def __init__(self, args, root):
        self.cx = args.cx.resolve(strict=True)
        self.root = root
        self.compiler = ["--compiler", "clang"] if args.semantic else []
        self.options = ["--semantic"] if args.semantic else []
        self.reports = []
        self.count = 0
        self.verified = []
        self.valid = None
        if args.validate:
            from jsonschema import Draft202012Validator
            schema = Path(__file__).resolve().parents[1] / "schema/automation.schema.json"
            self.valid = Draft202012Validator(json.loads(schema.read_bytes()))

    def run(self, *args, status=0, jobs=1, record=False):
        args = list(map(str, args))
        env = os.environ.copy()
        env["GIT_TRACE"] = str(self.root.parent / "unexpected-git.log")
        result = subprocess.run([self.cx, *args, "-j", str(jobs), "--offline", "--json"],
                                cwd=self.root, capture_output=True, env=env, timeout=600)
        self.count += 1
        check(result.returncode == status, (args, result.returncode, result.stderr[-500:],
                                             result.stdout[-1150:]))
        check(not Path(env["GIT_TRACE"]).exists(), "offline review invoked Git")
        data = json.loads(result.stdout)
        if record:
            if self.valid:
                e = next(self.valid.iter_errors(data), None)
                check(not e, (e.json_path, e.message[:780]) if e else "")
            self.reports.append(data)
        return data

    def change(self, *args, **kwargs):
        return self.run("evidence", "change", *args, record=True, **kwargs)

    def reject(self, *args, codes):
        result = self.change(*args, status=1)
        check(result.get("error", {}).get("code") in codes, result)


CFG = '[package]\nname="pixel"\nexports=["pixel"]\n[safety]\nmode="legacy"\n'
ORIGINAL = """module;
#include <cstdio>
export module pixel;
export int decode(long n) {
    auto f = std::fopen("samples/private.dat", "rb");
    if (!f) return -1;
    int code = std::fgetc(f);
    std::fclose(f);
    return code + n;
}
export constexpr int shift(int n){ return n + 4; }
"""
FIXED = ORIGINAL + "export int decode(int n) { return decode(long(n)) + 8; }\n"
PAYLOAD = b"!private-payload\x00\xff"


def calls(test):
    root = test.root
    put(root / "cx.toml", CFG)
    source = put(root / "src/pixel.cppm", ORIGINAL)
    data = put(root / "samples/private.dat", PAYLOAD)

    def pin(name, expr, *args, status=0):
        return test.run("scenario", "pin", name, expr, "--import", "pixel", "--sandbox",
                        *test.compiler, *args, status=status)

    observed = pin("no-check", "shift(2)")
    check(observed["status"] == "observed", observed)
    red = pin("red", "decode(1)", "--input", "samples/private.dat", "--expect", "42", status=1)
    check(red["status"] == "failed" and red["actual"] == 34, red)
    shift = pin("shift", "shift(1)", "--evaluation", "both", "--expect", "5")
    check(shift["constant"] == shift["actual"] == 5, shift)

    def reject_save(name, *args, codes=("change",)):
        test.reject("save", name, *test.compiler, *args, codes=codes)
        check(not (root / ".cx/changes" / name).exists(), "partially saved baseline")

    reject_save("no-check", "--scenario", "no-check")
    reject_save("duplicate", "--scenario", "red", "--scenario", "red")
    reject_save("runtime", "--scenario", "red", "--runtime", "static", codes=("runtime", "change"))
    reject_save("invalid", "--scenario", "red", "--scenarios-only", "--filter", "x",
                codes=("arguments",))
    data.write_bytes(b"altered")
    reject_save("changed", "--scenario", "red", codes=("input-changed",))
    data.write_bytes(PAYLOAD)
    test.verified.append("reject-unchecked-duplicate-changed-input")
    print("Passed freeze guards", flush=True)

    frozen = test.change("save", "trial", "--scenarios-only", "--scenario", "red",
                         "--scenario", "shift", "--sandbox", *test.compiler)
    check(not frozen["testsRequired"] and set(frozen["scenarios"]) == {"red", "shift"}, frozen)
    check(frozen["scenarios"]["red"]["contractId"] == red["contractId"] and
          frozen["scenarios"]["red"]["inputs"] == 1, frozen["scenarios"])
    check(not any(s in json.dumps(frozen) for s in ["private-payload", "decode(1)", "shift(1)"]),
          "save report exposed a call or private sample")
    check(test.change("show", "trial", "--require-id", frozen["id"]) == frozen, "show changed")
    test.reject("compare", "trial", "--require-id", "0" * 64, codes=("integrity",))
    test.reject("compare", "trial", "--scenario", "shift", codes=("arguments",))
    args = ["trial", "--require-id", frozen["id"], *test.options]
    base = root / ".cx/changes/trial"
    descriptor = base / "contracts/red.json"
    blob = base / "samples" / hashlib.sha256(PAYLOAD).hexdigest()
    actual = descriptor.read_bytes()
    descriptor.write_bytes(actual.replace(b'"expected":42', b'"expected":34'))
    test.reject("compare", *args, codes=("integrity",))
    descriptor.write_bytes(actual)
    blob.write_bytes(b"changed")
    test.reject("compare", *args, codes=("integrity",))
    blob.write_bytes(PAYLOAD)
    check(not list(base.glob("review-*.json")), "untrusted evidence triggered review")
    test.verified.append("check-id-contract-and-sample-before-evaluation")
    print("Passed frozen digest guards", flush=True)

    # No dependency on mutable local scenario records, history or loose data.
    live = root / ".cx/scenarios"
    put(live / "red/scenario.json", '{"expected":34}\n')
    shutil.rmtree(live / "shift")
    data.unlink()
    previous = inventory(live)
    good = overlay(root.parent / "good.json", **{"src/pixel.cppm": FIXED})
    wrong = root.parent / "wrong"
    put(wrong / "cx.toml", CFG)
    put(wrong / "src/pixel.cppm", ORIGINAL)
    put(wrong / "samples/private.dat", b")")  # A mutable input would make 34 look like 42.
    page = root.parent / "review.html"
    compared = test.change("compare", *args, "--overlay", good, "--candidate", wrong, "--out",
                           page, jobs=2, status=1)
    check(not compared["ok"] and compared["execution"]["parallelism"] == 2 and
          not compared["execution"]["latencyComparable"], compared["execution"])
    bad, ok = compared["candidates"]
    check(bad["status"] == "rejected" and bad["scenarios"]["red"]["after"]["actual"] == 34, bad)
    check(ok["status"] == "eligible" and ok["testStatus"] == "not-selected" and
          ok["cases"] == {}, ok)
    answer = ok["scenarios"]["red"]
    check([answer["before"]["actual"], answer["after"]["actual"], answer["expected"]] ==
          [34, 42, 42] and answer["outputChanged"] and answer["after"]["sandbox"], answer)
    check(answer["baselineStatus"] == "failed" and answer["status"] == "passed" and
          answer["contractId"] == red["contractId"], answer)
    if test.options:
        check(answer["bindingVerdict"] == "changed", answer)
        check(ok["scenarios"]["shift"]["bindingVerdict"] == "same", ok)
    check(ok["scenarios"]["shift"]["after"]["constant"] == 5, ok)
    html = page.read_text(encoding="utf8")
    check("Expected 42" in html and "Call · red" in html, html[:300])
    check(not any(s in json.dumps(compared) + html for s in
                  ["private-payload", "decode(1)", "shift(1)"]), "an expression leaked")
    check(source.read_bytes() == ORIGINAL.encode() and previous == inventory(live),
          "comparison modified a live scenario or source")
    test.verified.append("parallel-failed-to-passed-and-constant")
    print("Passed candidate isolation", flush=True)

    unbuildable = overlay(root.parent / "broken.json", **{"src/pixel.cppm": "#error broken\n"})
    refusal = test.change("apply", *args, "--overlay", unbuildable, status=1)
    candidate = refusal["candidates"][0]
    check(not refusal["applied"] and candidate["status"] == "not-run" and
          candidate["scenarios"]["red"]["status"] == "insufficient", candidate)
    check(source.read_bytes() == ORIGINAL.encode(), "failed trial entered the workspace")
    result = test.change("apply", *args, "--overlay", good)
    check(result["applied"] and source.read_bytes() == FIXED.encode() and
          result["appliedScenarios"]["red"]["after"]["actual"] == 42, result)
    check(result["appliedScenarios"]["shift"]["status"] == "passed", result)
    check(not data.exists() and previous == inventory(live), "apply changed scenario history")
    test.verified.append("insufficient-then-applied-and-rechecked")
    print("Passed frozen call apply", flush=True)


def mixed(test, ci):
    root = test.root
    put(root / "cx.toml", CFG + '[scenarios.blue]\nentry="blue"\n'
        'inputs=["samples/blue.dat"]\nsample={}\n')
    original = "export module pixel;\nexport int red(){return 1;}\nexport int blue(){return 8;}\n"
    source = put(root / "src/pixel.cppm", original)
    put(root / "samples/blue.dat", b"frozen")
    put(root / "tests/blue.cpp", '#include <cstdio>\nimport pixel;\nint main(){\n'
        '  if (auto p = std::fopen("destination.flag","rb")) {std::fclose(p);return 3;}\n'
        '  return blue()!=8;}\n')
    if ci:
        fmt = subprocess.run([test.cx, "fmt"], cwd=root, capture_output=True, timeout=120)
        test.count += 1
        check(fmt.returncode == 0, fmt.stderr)
    fixed = source.read_bytes().decode().replace("return 1", "return 2")
    call = test.run("scenario", "pin", "red", "red()", "--expect", "2", "--sandbox",
                    "--input", "samples/blue.dat", status=1)
    check(call["actual"] == 1, call)
    # The deliberately unbounded ordinary test below observes an undeclared
    # destination marker. AppContainer would correctly hide it. The frozen
    # scenario itself must always be sandboxed, including for this baseline.
    frozen = test.change("save", "basis", "--scenario", "red", "--runtime", "auto")
    check(frozen["testsRequired"], frozen)
    opts = ["basis", "--require-id", frozen["id"]]
    broken = overlay(root.parent / "regression.json",
                     **{"src/pixel.cppm": fixed.replace("return 8", "return 0")})
    rejected = test.change("compare", *opts, "--overlay", broken, status=1)["candidates"][0]
    check(rejected["status"] == "rejected" and rejected["testStatus"] == "failed" and
          rejected["scenarios"]["red"]["status"] == "passed", rejected)
    protected = overlay(root.parent / "protected.json",
                        **{"src/pixel.cppm": fixed, "tests/blue.cpp": "int main(){}\n"})
    blocked = test.change("compare", *opts, "--overlay", protected, status=1)["candidates"][0]
    check(blocked["status"] == "rejected" and blocked["protected"] == ["tests/blue.cpp"], blocked)
    test.verified.append("test-suite-and-frozen-calls-conjunction")
    print("Passed mixed criteria", flush=True)

    good = overlay(root.parent / "mixed.json", **{"src/pixel.cppm": fixed})
    before = (source.read_bytes(), (root / "cx.lock").read_bytes())
    # The extra file is deliberately absent from a snapshot. Only tests
    # executed in the actual destination will fail after candidate review.
    marker = put(root / "destination.flag", "present")
    test.reject("apply", *opts, "--overlay", good, codes=("change",))
    check(before == (source.read_bytes(), (root / "cx.lock").read_bytes()),
          "destination verification failed to roll back source and lock")
    marker.unlink()
    applied = test.change("apply", *opts, "--overlay", good)
    check(applied["applied"] and applied["appliedEvidence"]["status"] == "passed" and
          applied["appliedScenarios"]["red"]["status"] == "passed" and
          applied["appliedScenarios"]["red"]["after"]["sandbox"], applied)
    test.verified.append("post-apply-failure-rolls-back")
    print("Passed destination verification and rollback", flush=True)
    if ci:
        report = test.run("ci", "--sandbox", "--frozen", "basis", "--frozen-id", frozen["id"],
                          "--out", root.parent / "proof")
        check(report["frozen"]["testsRequired"] and report["frozen"]["cases"] == 1 and
              report["frozen"]["scenarios"] == 1, report.get("frozen"))
        test.verified.append("ci-frozen-scenario-and-test")
        print("Passed CI replay", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", type=Path, required=True)
    parser.add_argument("--tmp", type=Path, required=True)
    parser.add_argument("--out", type=Path)
    parser.add_argument("--responses", type=Path)
    parser.add_argument("--semantic", action="store_true", help="also check selected Clang calls")
    parser.add_argument("--validate", action="store_true")
    parser.add_argument("--ci", action="store_true", help="also run the complete local CI gate")
    args = parser.parse_args()
    args.tmp.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=args.tmp, prefix="review calls ") as tmp:
        root = Path(tmp)
        test = Test(args, root / "calls")
        calls(test)
        test.root = root / "mixed"
        mixed(test, args.ci)
    summary = {"format": "cx-review-tests/1", "os": os.name, "calls": test.count,
               "reports": len(test.reports), "verified": test.verified}
    if args.out:
        args.out.write_text(json.dumps(summary, indent=2) + "\n", encoding="utf8")
    if args.responses:
        args.responses.write_text(json.dumps(test.reports), encoding="utf8")
    print(f"Passed {test.count} commands and {len(test.reports)} review responses on {os.name}")


if __name__ == "__main__":
    main()
