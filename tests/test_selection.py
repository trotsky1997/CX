#!/usr/bin/env python3
"""Exercise test discovery, import filters, fixture isolation and exact failure replay."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import tempfile


def check(ok, message):
    if not ok:
        raise RuntimeError(message)


def exercise(cx, root):
    count = 0

    def call(*args, status=0):
        nonlocal count
        argv = [str(cx), *map(str, args)]
        if "--json" not in argv:
            argv.append("--json")
        result = subprocess.run(argv, cwd=root, capture_output=True, text=True, timeout=300)
        count += 1
        check(result.returncode == status,
              f"{argv} returned {result.returncode}\n"
              f"{result.stdout[-1800:]}\n{result.stderr[-1300:]}")
        return json.loads(result.stdout)

    def write(name, text):
        path = root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text)
        return path

    write("src/base.cppm", "export module math.base;\nexport int inc(int n){return n+1;}\n")
    write("src/facade.cppm", "export module math.facade;\nimport math.base;\n"
          "export int answer(){return inc(41);}\n")
    write("src/other.cppm", "export module other;\nexport int one(){return 1;}\n")
    write("tests/direct.cpp", "import math.base;\nint main(){return inc(41)!=42;}\n")
    write("tests/unrelated.cpp", "import other;\nint main(){return undefined_name;}\n")
    write("tests/plain.cpp", '#include <cstdio>\nint main(){std::fclose(std::fopen("ran","w"));}\n')
    fixture = write("fixture.txt", "abc\n")
    write("tests/through.cpp", r'''#include <cstdio>
#include <cstring>
import math.facade;
int main(int argc, char** argv) {
    if (argc < 2) return 99;
    if (auto f = std::fopen("fail", "r")) {
        std::fclose(f);
        if (std::strcmp(argv[1], "small")==0) return 7;
        std::fclose(std::fopen("overreach","w"));
    }
    std::printf("CX_RESULT {\"actual\":%d}\n", answer());
}
''')
    write("cx.toml", """[package]
name = "calc"
exports = ["math.facade"]

[scenarios.through]
entry = "answer"
inputs = ["fixture.txt"]
tags = ["smoke"]

[scenarios.through.cases.small]
want = 42

[scenarios.through.cases.small_extra]
want = 42
""")
    call("lock", "--dev", "--offline")
    common = ["test", "-j", "1", "--locked", "--offline"]
    by_module = [*common, "--module", "math.base"]
    small, extra = "calc/through/small", "calc/through/small_extra"
    direct = "calc/direct"
    listing = call(*by_module, "--list")
    check(listing["format"] == "cx-test-list/1" and listing["selected"] == 3 and
          listing["available"] == 5 and set(listing["cases"]) == {small, extra, direct}, listing)
    check(listing["imports"][small]["direct"] == ["math.facade"] and
          listing["imports"][small]["reachable"] == ["math.base", "math.facade"] and
          listing["imports"][small]["matched"] == ["math.base"] and
          listing["imports"][small]["source"].endswith("through.cpp"), listing)
    check(listing["selection"]["calc/unrelated"] == "excluded by module" and
          not (root / "ran").exists(), "listing started a test")
    check(call(*common, "--list", "-m", "math.facade", "-m", "other")["selected"] == 3,
          "module union failed")
    check(call(*by_module, "--list", "--tag", "smoke", "--filter", "extra")["selected"] == 1,
          "tag and name filters were not intersected")
    baseline = call(*by_module, "--save", "first")
    check(baseline["passed"] == 3 and set(baseline["cases"]) == {small, extra, direct} and
          not (root / "ran").exists(), baseline)
    check(call(*by_module, "--affected", "--tag", "smoke")["skipped"] == 2,
          "affected cases did not respect module selection")
    check(call(*by_module, "--case", small, "--since", "first")["changes"] == {},
          "comparison widened an exact case")
    none = call(*common, "--module", "absent", status=1)
    check(none["error"]["code"] == "test-selection" and
          none["selection"]["cases"][small] == "excluded by module", none)
    check(call(*common, "-m", "other", status=1)["error"]["code"] == "compiler",
          "a selected broken test was omitted")
    write("fail", "fail only one named sample")
    failed = call(*by_module, "--case", small, "--timeout", "15", status=1)
    check(set(failed["cases"]) == {small} and failed["failed"] == 1, failed)
    row = failed["cases"][small]
    check(row["inputs"]["fixture.txt"] == hashlib.sha256(fixture.read_bytes()).hexdigest() and
          row["arguments"][0] == "small" and row["contract"]["case"]["want"] == 42, row)
    replay = row["replay"]
    args = replay["argv"]
    check(Path(replay["cwd"]).samefile(root) and args[:2] == ["cx", "test"] and
          args[args.index("--case")+1] == small and args[args.index("--timeout")+1] == "15" and
          "--locked" in args and "--offline" in args, replay)
    repeated = call(*args[1:], status=1)
    check(set(repeated["cases"]) == {small} and not (root / "overreach").exists() and
          not (root / "ran").exists(), "replay selected a similarly named case")
    (root / "fail").unlink()
    check(call(*args[1:])["passed"] == 1, "replay did not rerun the fixed case")
    write("cx.toml", """[package]
name = "plain"
[native]
kind = "test"
sources = ["program.cpp"]
label = "ordinary"
""")
    write("program.cpp", "int main(){return invalid_program;}\n")
    native = call("test", "--list", "--offline")
    check(native["selected"] == 1 and "plain/ordinary" in native["cases"], native)
    print(f"Passed {count} test selection commands on {os.name}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", type=Path, required=True)
    parser.add_argument("--tmp", type=Path, required=True)
    options = parser.parse_args()
    options.tmp.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=options.tmp, prefix="module selection ") as directory:
        exercise(options.cx.resolve(strict=True), Path(directory))
