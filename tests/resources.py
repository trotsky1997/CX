"""Exercise the same measured contract through test, review and CI."""
from argparse import ArgumentParser
import hashlib
import json
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
ID = "pixels/scratch/sample"
CONFIG = """[package]
name = "pixels"
exports = ["pixels"]

[safety]
mode = "legacy"

[scenarios.scratch]
entry = "render"
sample = { want = 42 }

[scenarios.scratch.budget]
baseline = "One row, one instrumented copy, one uncontended lock"
peak-extra-bytes = 16
allocated-bytes = 16
allocation-count = 1
remaining-bytes = 0
copied-bytes = 4
blocking-call-count = 1
test-binary-bytes = 100_000_000
"""
SOURCE = "export module pixels;\nexport constexpr int repetitions() { return 1; }\n"
TEST = r'''#include <cx/test.hpp>
#include <array>
#include <mutex>
import pixels;

int main(int argc, char** argv) {
    std::array<std::byte, 512> buffer{};
    std::pmr::monotonic_buffer_resource arena(buffer.data(), buffer.size(),
                                               std::pmr::null_memory_resource());
    return cx::resource_scenario(argc, argv, "render", [](const cx::json&, cx::resource_measurement& record) {
        auto p = record.memory.allocate(16);
        record.memory.deallocate(p, 16);
        std::array<std::byte, 5> row{};
        row[0] = std::byte{42};
        std::span pixels(row);
        std::mutex gate;
        for (int i=0; i<repetitions(); ++i) {
            record.blocking_call(&std::mutex::lock, gate);
            gate.unlock();
            record.copy_bytes(pixels.subspan(1), pixels.first(4));
        }
        record.copy_bytes({}, {});
        try {
            record.copy_bytes(pixels.first(1), pixels.first(2));
            return -1;
        } catch(const std::length_error&) {}
        return std::to_integer<int>(row[1]);
    }, arena);
}
'''
FAKE = r'''#include <iostream>
int main() {
  std::cout << R"(CX_RESULT {"actual":42,"peakExtraBytes":16,"allocatedBytes":16,"allocationCount":1,"remainingBytes":0,"blockingCallCount":-1,"copiedBytes":"0","testBinaryBytes":0})" << '\n';
}
'''
OVERFLOW = r'''#include <cx/test.hpp>
int main(int argc, char** argv) {
    return cx::resource_scenario(argc, argv, "render", [](const cx::json&, cx::resource_measurement& record) {
        record.record_copy((std::numeric_limits<std::uint64_t>::max)());
        try { record.record_copy(1); } catch (const std::overflow_error&) {}
        return 42;
    });
}
'''


def write(file, text):
    file.parent.mkdir(exist_ok=True, parents=True)
    file.write_text(text, encoding="utf8", newline="\n")


def expect(ok, reason):
    if not ok:
        raise AssertionError(str(reason)[-1200:])


def exercise(opt, folder):
    root = folder / "own project"
    write(root / "cx.toml", CONFIG)
    source = root / "src/pixels.cppm"
    write(source, SOURCE)
    test = root / "tests/scratch.cpp"
    write(test, TEST)
    records = []
    commands = []
    validator = None
    if opt.validate:
        from jsonschema import Draft202012Validator
        validator = Draft202012Validator(json.loads((ROOT / "schema/automation.schema.json").read_bytes()))

    def run(*args, status=0):
        cmd = [opt.cx, *args]
        if args[0] != "fmt":
            cmd.append("--json")
        result = subprocess.run(cmd, cwd=root, capture_output=True, timeout=1200)
        commands.append([args[0], status])
        expect(result.returncode == status,
               (args, result.returncode, result.stdout[-480:], result.stderr[-680:]))
        if args[0] == "fmt":
            return
        data = json.loads(result.stdout)
        if (data.get("command") in ("test", "ci", "change") or
                data.get("format") in ("cx-ci/1", "cx-config-check/1") or "candidates" in data):
            if validator:
                validator.validate(data)
            records.append(data)
        return data

    run("fmt")
    run("lock", "--dev", "--offline")
    row = run("test", "--offline")["cases"][ID]
    checks = row["resourceChecks"]
    want = {"peakExtraBytes": 16, "allocatedBytes": 16, "allocationCount": 1,
            "remainingBytes": 0, "copiedBytes": 4, "blockingCallCount": 1}
    expect(set(checks) == set(want) | {"testBinaryBytes"}, checks)
    for name, count in want.items():
        expect(checks[name] == {"source": "reported", "actual": count,
                                "limit": count, "status": "passed"}, checks[name])
    size = checks["testBinaryBytes"]
    expect(size["source"] == "executable" and 0 < size["actual"] <= size["limit"], size)
    expect(run("test", "--affected", "--offline")["skipped"] == 1, "missed reuse")
    print("Passed PMR delegation, overlap, copy bounds, mutex, file and cache checks", flush=True)

    fixed = source.read_text()
    overlay = folder / "edit.json"
    write(overlay, json.dumps({"src/pixels.cppm": fixed.replace("return 1;", "return 2;")}))
    run("change", "save", "budget", "--offline")
    review = run("change", "compare", "budget", "--overlay", overlay, "--offline", status=1)
    candidate = review["candidates"][0]
    excess = candidate["cases"][ID]
    expect(candidate["status"] == "rejected" and excess["status"] == "budget-exceeded", candidate)
    for field, count in [("copiedBytes", 8), ("blockingCallCount", 2)]:
        check = excess["resourceChecks"][field]
        expect(check["status"] == "exceeded" and check["actual"] == count, check)
    expect(source.read_text() == fixed, "review changed the original")
    data = run("ci", "--offline", "--out", folder / "good")
    expect(data["tests"][ID]["resourceChecks"] == checks, data["tests"][ID])
    write(source, fixed.replace("return 1;", "return 2;"))
    data = run("ci", "--offline", "--out", folder / "failed", status=1)
    for field in ("copiedBytes", "blockingCallCount"):
        expect(data["tests"][ID]["resourceChecks"][field]["status"] == "exceeded", data["tests"])
    print("Passed frozen review and passing/failing CI", flush=True)

    write(source, fixed)
    write(root / "cx.toml", CONFIG.replace("100_000_000", "0"))
    write(test, FAKE)
    run("lock", "--dev", "--offline")
    false = run("test", "--offline", status=1)["cases"][ID]
    observed = false["resourceChecks"]
    expect(false["evidence"] == "insufficient", false)
    for field in ("copiedBytes", "blockingCallCount"):
        expect(observed[field]["status"] == "insufficient" and "actual" not in observed[field], observed)
    measured = observed["testBinaryBytes"]
    expect(measured["actual"] > 0 and measured["status"] == "exceeded", measured)
    expect(false["observation"]["testBinaryBytes"] == measured["actual"], false)
    write(test, OVERFLOW)
    failed = run("test", "--offline", status=1)["cases"][ID]
    expect("incomplete resource counters" in failed["stderr"], failed)
    expect(failed["resourceChecks"]["copiedBytes"]["status"] == "insufficient", failed)
    write(root / "cx.toml", CONFIG.replace("copied-bytes = 4", "copied-bytes = -1"))
    invalid = run("config", "--check", status=1)
    expect(invalid["format"] == "cx-config-check/1" and invalid["status"] == "invalid" and
           invalid["diagnostics"][0]["code"] == "toml", invalid)
    print("Passed invalid reports, executable size spoofing, overflow and schema checks", flush=True)
    if opt.responses:
        write(opt.responses, json.dumps(records))
    return {"format": "cx.resource-checks/1", "host": os.name, "commands": len(commands),
            "reports": len(records), "schemaChecks": len(records) if validator else 0,
            "driverSha256": hashlib.sha256(opt.cx.read_bytes()).hexdigest(),
            "baseline": checks, "rejected": excess["resourceChecks"], "malformed": observed,
            "overflow": failed["resourceChecks"]["copiedBytes"]["status"]}


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("--cx", type=Path, required=True)
    parser.add_argument("--tmp", type=Path, required=True)
    parser.add_argument("--validate", action="store_true")
    parser.add_argument("--out", type=Path)
    parser.add_argument("--responses", type=Path)
    opt = parser.parse_args()
    opt.cx = opt.cx.resolve(strict=True)
    opt.tmp.mkdir(exist_ok=True, parents=True)
    with tempfile.TemporaryDirectory(dir=opt.tmp, prefix="cx resource ") as tmp:
        report = exercise(opt, Path(tmp))
    if opt.out:
        write(opt.out, json.dumps(report, indent=2) + "\n")
    print("Passed", report["commands"], "commands and", report["reports"], "reports")


if __name__ == "__main__":
    main()
