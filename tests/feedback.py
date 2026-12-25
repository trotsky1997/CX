#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Measure feedback, launch a fresh consumer, and change a snapshot after the first result."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import tempfile
import threading

ROOT = Path(__file__).resolve().parents[1]


def check(condition, evidence):
    if not condition:
        raise AssertionError(evidence)


def sha(p):
    return hashlib.sha256(p.read_bytes()).hexdigest()


def write(path, content):
    path.parent.mkdir(parents=True, exist_ok=True)
    if isinstance(content, dict):
        content = json.dumps(content)
    path.write_text(content, encoding="utf-8", newline="\n")
    return path


class Check:
    def __init__(self, args, parent):
        self.cx = args.cx.resolve(strict=True)
        self.parent = parent
        self.count = self.verified = 0
        self.responses = []
        self.validate = None
        if args.validate:
            from jsonschema import Draft202012Validator
            schema = json.loads((ROOT / "schema/automation.schema.json").read_bytes())
            Draft202012Validator.check_schema(schema)
            self.validate = Draft202012Validator(schema).validate

    def run(self, root, *args, status=0, change=None):
        command = [self.cx, *map(str, args), "--json"]
        if change is None:
            p = subprocess.run(command, cwd=root, capture_output=True, timeout=480)
            out, err = p.stdout, p.stderr
        else:
            with subprocess.Popen(command, cwd=root, stdout=subprocess.PIPE, stderr=subprocess.PIPE) as p:
                timer = threading.Timer(480, p.kill)
                timer.start()
                try:
                    lines = []
                    while line := p.stderr.readline():
                        lines.append(line)
                        if b"Feedback  " in line:
                            change()
                            break
                    out, rest = p.communicate(timeout=460)
                    err = b"".join(lines) + rest
                    check(b"Feedback  " in err, err[-500:])
                finally:
                    timer.cancel()
        self.count += 1
        check(p.returncode == status, (args, p.returncode, out[:680], err[-920:]))
        data = json.loads(out)
        if data.get("format") in ("cx-ci/1", "cx.feedback-summary/1"):
            self.responses.append(data)
            if self.validate:
                self.validate(data)
                self.verified += 1
        return data

    def project(self, name):
        root = self.parent / name
        write(root / "cx.toml", '[package]\nname = "cost"\nexports = ["cost"]\n[safety]\nmode = "legacy"\n')
        write(root / "src/cost.cppm",
              "export module cost;\nexport constexpr int add(int x) { return x + 1; }\n")
        write(root / "tests/unit.cpp", "import cost;\nint main() { return add(5) < 1; }\n")
        write(root / "samples/price.dat", "sample-with-private-details")
        formatted = subprocess.run([self.cx, "fmt"], cwd=root, capture_output=True, timeout=90)
        self.count += 1
        check(formatted.returncode == 0, formatted.stderr[-380:])
        self.run(root, "lock", "--dev", "--offline")
        return root

    def verify(self, root, test, *, status=0, change=None):
        dest = self.parent / test
        doc = self.run(root, "ci", "--offline", "--sandbox", "--feedback", "--scenario", "price",
                       "--out", dest, "-j", "1", status=status, change=change)
        report = dest / "report.json"
        check(json.loads(report.read_bytes()) == doc and doc["status"] == status, doc)
        check(sha(report) == json.loads((dest / "files.json").read_bytes())["report.json"], dest)
        f = doc["feedback"]
        excluded = ("sample-with-private", "add(7)", '"actual"', '"expected"', str(self.parent))
        check(all(x not in json.dumps(f) for x in excluded), f)
        early, full = f["local"], f["validation"]
        key = "readyUs" if early["status"] != "blocked" else "reasonUs"
        check(0 < early[key] <= full["elapsedUs"], f)
        check(("finishedUs" in full) == full["complete"], full)
        if full["complete"]:
            check(full["finishedUs"] == full["elapsedUs"] and not full["missing"], f)
        return f, report

    def suite(self):
        first = self.project("original")
        remote = self.project("second clean checkout")
        packet = self.parent / "price.json"
        pin = self.run(first, "evidence", "scenario", "pin", "price", "add(7)", "--expect", "9", "--import",
                       "cost", "--evaluation", "both", "--sandbox", "--input", "samples/price.dat",
                       "--offline", status=1)
        check(pin["actual"] == 8 and pin["constant"] == 8, pin)
        self.run(first, "evidence", "scenario", "export", "price", "--evidence", "--at", "1", "--out", packet)
        ref = json.loads(packet.read_bytes())
        self.run(remote, "evidence", "scenario", "import", packet, "--sha256", sha(packet))
        failing, failed = self.verify(remote, "failing", status=1)
        check(failing["local"]["status"] == "failed" and failing["validation"]["status"] == "failed"
              and failing["handoff"]["failureReproduced"], failing)
        item = {"kind": "state", "id": ref["id"], "origin": "clean-A", "runner": "clean-B",
                "report": "failing/report.json", "sha256": sha(failed),
                "recoveryActions": 0, "wrongConclusions": 0}

        def summary(items, status=0):
            batch = write(self.parent / "batch.json", {"format": "cx.feedback-batch/1", "failures": items})
            return self.run(remote, "ci", "--feedback-summary", batch, status=status)

        actual = summary([item])
        check(actual["total"]["independentRate"] == 1 and actual["total"]["wrongConclusions"] == 0, actual)
        check(summary([{**item, "runner": item["origin"]}])["total"]["reproduced"] == 0, item)
        # A missing handoff result must count in the denominator, even for unsupported devices.
        withheld = summary([item, {"kind": "device", "id": "b" * 64, "origin": "lab"}])
        check(withheld["total"]["independentRate"] == .5 and
              withheld["byKind"]["pure"]["independentRate"] is None and
              withheld["byKind"]["device"]["independentRate"] == 0 and
              withheld["total"]["manualRecoveryActions"] is None, withheld)
        for bad in ([item, item], [{**item, "sha256": "0" * 64}], [{**item, "id": "0" * 64}],
                    [{**item, "recoveryActions": -1}], [{**item, "report": "../report.json"}]):
            check(summary(bad, 1).get("ok") is False, bad)
        # A valid file digest alone must never turn inconsistent internal evidence into a match.
        for edits in (("feedback", "local", "readyUs", -1),
                      ("feedback", "validation", "elapsedUs", 0),
                      ("feedback", "validation", "status", "passed"),
                      ("feedback", "validation", "missing", ["test"]),
                      ("feedback", "handoff", "failureReproduced", False),
                      ("feedback", "validation", "replay", "program", "0" * 64),
                      ("stages", "scenario/price", 0), ("status", 0)):
            tampered = json.loads(failed.read_bytes())
            obj = tampered
            for field in edits[:-2]:
                obj = obj[field]
            obj[edits[-2]] = edits[-1]
            modified = write(self.parent / "altered.json", tampered)
            check(not summary([{**item, "report": modified.name, "sha256": sha(modified)}], 1)["ok"], edits)
        mismatch = self.run(remote, "ci", "--feedback", "--scenario", "price", "--release",
                            "--out", self.parent / "different-profile", "--offline", status=1)
        check(mismatch["feedback"]["local"]["reason"] == "feedback" and
              mismatch["feedback"]["validation"]["status"] == "blocked", mismatch)
        source = remote / "src/cost.cppm"
        before = source.read_text(encoding="utf-8")
        check("x + 1" in before, before)
        write(source, before.replace("x + 1", "x + 2"))
        fixed, passed = self.verify(remote, "fixed")
        check(fixed["local"]["status"] == "passed" and fixed["validation"]["status"] == "passed"
              and fixed["handoff"]["failureReproduced"] is False
              and fixed["contractId"] == failing["contractId"]
              and fixed["workspaceSha256"] != failing["workspaceSha256"], fixed)
        check(summary([{**item, "report": "fixed/report.json", "sha256": sha(passed)}])
              ["total"]["reproduced"] == 0, fixed)

        def mutate():
            write(remote / "review.txt", "New input while CI was running")

        stale, _ = self.verify(remote, "stale", status=1, change=mutate)
        check(stale["preventedStale"] and stale["validation"]["status"] == "stale", stale)
        write(remote / "samples/price.dat", "changed")
        broken, declined = self.verify(remote, "blocked", status=1)
        declined_summary = summary([{**item, "report": "blocked/report.json", "sha256": sha(declined)}])
        check(declined_summary["total"]["reported"] == 1 and
              declined_summary["total"]["reproduced"] == 0, declined_summary)
        check(broken["local"]["reason"] == "input-changed" and broken["validation"]["missing"] and
              broken["validation"]["status"] == "blocked", broken)
        rejected = self.run(remote, "ci", "--feedback", status=1)
        check(not rejected["ok"], rejected)
        return {"format": "cx.feedback-tests/1", "commands": self.count,
                "schemaChecks": self.verified, "host": os.name, "driverSha256": sha(self.cx),
                "scope": "Two local workspaces on one machine. Runner IDs are declared in a test batch.",
                "failed": failing, "fixed": fixed, "blocked": broken, "stale": stale,
                "fixtureSummary": actual, "missingDeviceFixture": withheld}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", type=Path, required=True)
    parser.add_argument("--tmp", type=Path)
    parser.add_argument("--validate", action="store_true")
    parser.add_argument("--out", type=Path)
    parser.add_argument("--responses", type=Path, help="local raw responses for cross-host schema checks")
    args = parser.parse_args()
    if args.tmp:
        args.tmp.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=args.tmp, prefix="feedback ") as directory:
        test = Check(args, Path(directory).resolve())
        result = test.suite()
    if args.responses:
        with args.responses.open("x", encoding="utf8") as output:
            print(json.dumps(test.responses), file=output)
    if args.out:
        with args.out.open("x", encoding="utf8") as output:
            json.dump(result, output, indent=2)
            output.write("\n")
    print("Passed", result["commands"], "commands and", result["schemaChecks"], "schema checks")


if __name__ == "__main__":
    main()
