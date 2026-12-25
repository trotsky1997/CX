#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""End-to-end runtime profile, module, link, cache and SDK integrity checks."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

WIN = os.name == "nt"
EXE = ".exe" if WIN else ""


def require(ok, why):
    if not ok:
        raise RuntimeError(why)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--cx", type=Path, required=True)
    ap.add_argument("--cxc", type=Path, required=True)
    ap.add_argument("--work", type=Path, required=True)
    ap.add_argument("--json", type=Path)
    options = ap.parse_args()
    options.work.mkdir(exist_ok=True, parents=True)
    cx = options.cx.resolve(strict=True)
    sdk = options.cxc.resolve(strict=True).parents[1]
    env = {k: v for k, v in os.environ.items() if not k.startswith("CX_")}
    records = []
    with tempfile.TemporaryDirectory(dir=options.work, prefix="runtime check ") as temp:
        root = Path(temp).resolve()
        # Always alter a private copy, including when the input is an installed SDK.
        private = root / "private"
        shutil.copytree(sdk, private, symlinks=not WIN)
        env.update(CX_CXC=str(private / "bin" / ("cxc" + EXE)), NO_COLOR="1",
                   CX_SDK_STORE=str(root / "store"), CX_TARGET_STORE=str(root / "targets"),
                   CX_MODULE_CACHE=str(root / "modules"))
        project = root / "app"
        project.mkdir()

        def call(*args, error=None, cwd=project):
            p = subprocess.run([cx, "--json", *args], cwd=cwd, env=env, capture_output=True, timeout=360)
            try:
                data = json.loads(p.stdout)
            except ValueError as exc:
                raise RuntimeError((args, p.returncode, p.stdout[:500], p.stderr[-900:])) from exc
            if error:
                require(p.returncode and data.get("error", {}).get("code") == error,
                        (args, error, str(data)[:900]))
            else:
                require(p.returncode == 0, (args, str(data)[:900], p.stderr[-600:]))
            records.append({"args": args, "status": p.returncode, "expectedError": error})
            return data

        def check_program(data, expected="cx-runtime"):
            require(data["stdout"].strip() == expected and data["exitCode"] == 0, "unexpected output")
            program = data["executable"]
            inspect = private / "bin" / ("objdump" + EXE)
            out = subprocess.check_output([str(inspect) if inspect.is_file() else "objdump", "-p", program],
                                          text=True, errors="replace")
            if WIN:
                require(re.findall(r"DLL Name:\s*(\S+)", out.lower(), re.I) == ["kernel32.dll"], out[:800])
            else:
                require("NEEDED" not in out and "INTERP" not in out, out[:800])
            return Path(program).stat().st_size

        manifest = '[package]\nname = "hello"\nversion = "1.0.0"\ncpp = 23\n'
        project_file = project / "cx.toml"
        project_file.write_text(manifest + '\n[toolchain]\nruntime = "freestanding"\n')
        main_file = project / "src/main.cpp"
        main_file.parent.mkdir()
        source = ('import cx.runtime;\n'
                  'int main() { int n{}; cx::rt::buffer b(1024); '
                  'return b && cx::rt::checked_add(5, 6, n) && n == 11 && '
                  'cx::rt::println("cx-runtime") ? 0 : 1; }\n')
        main_file.write_text(source)
        tools = call("toolchain", "show")
        require("freestanding" in tools["runtimeModes"] and len(tools["bundledModules"]) == 7, "incomplete SDK")
        require(tools["freestandingStd"] == "cxlibcpp/2", "missing cxlibcpp capability")
        call("new", "starter", "--runtime", "freestanding", cwd=root)
        pinned = call("toolchain", "pin", "cxc", cwd=root / "starter")
        require(pinned["compiler"]["runtime"] == "freestanding" and
                len(pinned["compiler"]["runtimeSha256"]) == 64, "pin lost the runtime")
        header = (root / "starter/src/main.cpp").read_text()
        require(header.startswith("import std;") and "return " not in header, "unexpected starter")
        sample = call("run", "--locked", "--offline", cwd=root / "starter")
        require(sample["stdout"].strip() == "Hello, starter!", "unexpected starter output")
        call("new", "duo", "--workspace", "--runtime", "freestanding", cwd=root)
        require(call("run", "--release", "--offline", cwd=root / "duo")["stdout"].strip()
                == "Hello, duo!", "unexpected workspace output")
        call("lock", "--offline")
        first = call("build", "--locked", "--offline", "--release")
        require(first["compiler"]["runtime"] == "freestanding" and first["compiled"] == 2, str(first)[:500])
        digest = first["compiler"]["runtimeSha256"]
        require(len(digest) == 64 and digest in (project / "cx.lock").read_text(), "missing runtime pin")
        warm = call("build", "--locked", "--offline", "--release")
        require(warm["compiled"] == 0 and warm["cached"] == 2, "expected a module and object cache hit")
        size = check_program(call("run", "--locked", "--offline", "--release"))
        call("check", "--locked", "--offline")
        call("build", "--runtime", "shared", error="runtime")
        if shutil.which("g++"):
            call("check", "--compiler", "gcc", error="runtime")
        example = ('import std;\n'
                   'int main() { std::vector<int> v{1,2,3}; '
                   'std::println("Hello, {}!", std::string("cx")); '
                   'for (auto n : v) std::println("{}", n); return 0; }\n')
        main_file.write_text(example)
        std_build = call("build", "--release", "--locked", "--offline")
        require(std_build["compiler"]["freestandingStd"] == "cxlibcpp/2", std_build["compiler"])
        std_size = check_program(call("run", "--release", "--offline", "--locked"), "Hello, cx!\n1\n2\n3")
        warm_std = call("build", "--release", "--offline", "--locked")
        require(warm_std["compiled"] == 0 and warm_std["cached"] == 2, "cxlib++ cache miss")
        call("check", "--offline", "--locked")
        strict = call("run", "--strict", "--release", "--offline")
        check_program(strict, "Hello, cx!\n1\n2\n3")
        main_file.write_text('import std;\nint main(){ int n=0; int *p=&n; return *p; }\n')
        rejected = call("build", "--strict", "--release", "--offline", error="compiler")
        require("CX1003" in str(rejected), "user pointer escaped strict verification")
        main_file.write_text('import std;\nimport cx.runtime;\n'
                             'int main() { int n{}; if(!cx::rt::checked_mul(6,7,n)) return 1; '
                             'std::println("{}",n);return 0; }\n')
        check_program(call("run", "--offline", "--locked"), "42")
        index_path = private / "share/cxc/sdk.json"
        index = json.loads(index_path.read_bytes())
        wait_api = ("cx/condition_state.hpp", "cx/condition_variable.hpp", "cxlib/condition_variable")
        vector = next(n for n in index["files"] if n.endswith("/cx/vector.hpp"))
        include = vector.removesuffix("cx/vector.hpp")
        wait_api = [include + relative for relative in wait_api]
        coordination = [include + path for path in ("cx/latch.hpp", "cx/barrier.hpp", "cxlib/latch", "cxlib/barrier")]
        has_coordination = all(n in index["files"] for n in coordination)
        require(tools.get("freestandingLatchBarrier") == has_coordination, "latch/barrier capability drift")
        has_waits = all(n in index["files"] for n in wait_api)
        require(tools.get("freestandingConditionVariable") == has_waits, "wait API capability drift")
        if has_waits:
            # Exercise the installed std module. The mutex orders both access to
            # the value and notification at thread exit. No sleeps or polling.
            main_file.write_text(
                'import std;\nint main(){ std::mutex m; std::condition_variable cv; '
                'int result=0; std::thread worker([&]{ std::unique_lock lock(m); '
                'result=42; std::notify_all_at_thread_exit(cv,std::move(lock)); }); '
                '{ std::unique_lock lock(m); cv.wait(lock,[&]{return result!=0;}); } '
                'worker.join(); std::println("{}", result); return 0; }\n')
            check_program(call("run", "--release", "--locked", "--offline"), "42")
            denied = call("check", "--strict", "--offline", error="compiler")
            require("CX1015" in str(denied), "unscoped thread accepted a local borrow")
            main_file.write_text("""import std;

struct Channel {
    std::mutex mutex;
    std::condition_variable ready;
    int result = 0;
};

int main() {
    auto channel = std::make_shared<Channel>();
    std::thread worker([channel] {
        std::unique_lock lock(channel->mutex);
        channel->result = 42;
        std::notify_all_at_thread_exit(channel->ready, std::move(lock));
    });
    {
        std::unique_lock lock(channel->mutex);
        channel->ready.wait(lock, [channel] { return channel->result != 0; });
    }
    worker.join();
    std::println("{}", channel->result);
    return 0;
}
""")
            check_program(call("run", "--strict", "--release", "--offline"), "42")
            if has_coordination:
                main_file.write_text("""import std;

struct Batch {
    std::latch ready{1};
    std::barrier<> stage{2};
    int value = 0;
};

int main() {
    auto batch = std::make_shared<Batch>();
    std::thread worker([batch] {
        batch->value = 21;
        batch->ready.count_down();
        batch->stage.arrive_and_wait();
        batch->value *= 2;
        batch->stage.arrive_and_drop();
    });
    batch->ready.wait();
    int initial = batch->value;
    batch->stage.arrive_and_wait();
    batch->stage.arrive_and_wait();
    worker.join();
    std::println("{} -> {}", initial, batch->value);
    return 0;
}
""")
                check_program(call("run", "--strict", "--release", "--offline"), "21 -> 42")
                cached = call("build", "--strict", "--release", "--locked", "--offline")
                require(cached["compiled"] == 0 and cached["cached"] == 2, "coordination cache miss")
                call("check", "--strict", "--offline", "--locked")
            for name in wait_api + (coordination if has_coordination else []):
                file = private / name
                contents = file.read_bytes()
                file.write_bytes(contents + b"\n")
                call("build", "--release", "--locked", error="runtime")
                file.write_bytes(contents)
                old_digest = index["files"].pop(name)
                index_path.write_text(json.dumps(index))
                call("build", "--release", "--locked", error="runtime")
                index["files"][name] = old_digest
                index_path.write_text(json.dumps(index))
            for name, symbol in (("libcxcabi.a", b"cxcabi_after_tls\0"),
                                 ("libcxlibcpp.a", b"_ZN2cx6detail12timed_wait32EPKjjy\0")):
                path = next(n for n in index["files"] if n.endswith("/" + name))
                contents = (private / path).read_bytes()
                require(symbol in contents, "incomplete condition-variable ABI")
                corrupted = contents.replace(symbol, b"X" + symbol[1:], 1)
                (private / path).write_bytes(corrupted)
                index["files"][path] = hashlib.sha256(corrupted).hexdigest()
                index_path.write_text(json.dumps(index))
                call("build", "--release", error="runtime")
                (private / path).write_bytes(contents)
                index["files"][path] = hashlib.sha256(contents).hexdigest()
                index_path.write_text(json.dumps(index))
            check_program(call("run", "--release", "--locked", "--offline"),
                          "21 -> 42" if has_coordination else "42")
        else:
            # A pinned pre-wait target remains usable until an extra header
            # appears outside its compiler inventory.
            stray = private / wait_api[-1]
            require(not stray.exists(), "unexpected condition-variable compatibility header")
            stray.write_bytes(b"// untracked\n")
            call("build", "--release", "--locked", error="runtime")
            stray.unlink()
        if not has_coordination:
            stray = private / coordination[-1]
            require(not stray.exists(), "unexpected coordination compatibility header")
            stray.write_bytes(b"// untracked\n")
            call("build", "--release", "--locked", error="runtime")
            stray.unlink()
        header = vector
        path = private / header
        original = path.read_bytes()
        path.write_bytes(original + b"\n")
        call("build", "--release", "--locked", error="runtime")
        index["files"][header] = hashlib.sha256(path.read_bytes()).hexdigest()
        index_path.write_text(json.dumps(index))
        call("build", "--release", "--locked", error="locked")
        path.unlink()
        call("check", "--offline", error="runtime")
        path.write_bytes(original)
        index["files"][header] = hashlib.sha256(original).hexdigest()
        index_path.write_text(json.dumps(index))
        main_file.write_text(source)
        loose = root / "entry.cpp"
        loose.write_text(source)
        check_program(call("run", "entry.cpp", "--runtime", "freestanding", "--release", cwd=root))
        loose.write_text(example)
        check_program(call("run", "entry.cpp", "--runtime", "freestanding", "--release", cwd=root),
                      "Hello, cx!\n1\n2\n3")
        project_file.write_text(manifest)
        main_file.write_text("int main() { return 0; }\n")
        hosted = call("toolchain", "pin", "cxc")
        require(len(hosted["compiler"]["extensionsSha256"]) == 64, "pin lost installed modules")
        call("lock", "--runtime", "freestanding")
        call("build", "--locked", "--runtime", "freestanding")
        call("lock", "--runtime", "static")
        run = call("run", "--locked", "--runtime", "static")
        require(run["compiler"]["runtime"] == "static", "wrong hosted runtime")
        require("runtime/static" in (project / "cx.lock").read_text() and
                "runtime/freestanding" in (project / "cx.lock").read_text(), "selection keys collapsed")
        project_file.write_text(manifest + '\n[toolchain]\nruntime = "freestanding"\n'
                                '\n[native]\nkind = "app"\nsources = ["src/main.cpp"]\n')
        main_file.write_text(source.replace("import cx.runtime;", "#include <cx/freestanding.hpp>"))
        native = call("build", "--release")
        require("--runtime=freestanding" in native["units"][0]["arguments"] and
                "--runtime=freestanding" in next(iter(native["links"].values())), "native runtime missing")
        check_program(call("run", "--release", "--locked"))
        index_path = private / "share/cxc/sdk.json"
        index = json.loads(index_path.read_bytes())
        # Simulate a coherent set of file hashes for an incompatible older ABI.
        # The preflight must inspect the linker index before compiling anything.
        abi = next(n for n in index["files"] if n.endswith("/libcxcabi.a"))
        original = (private / abi).read_bytes()
        symbol = b"_ZSt9terminatev\x00"
        require(symbol in original, "missing ABI symbol in SDK under test")
        for invalid in (original.replace(symbol, b"_ZSt9terminatXv\x00", 1),
                        original[:68] + b"\xff\xff\xff\xff" + original[72:],
                        original[:80], original[:72] + b"\xff\xff\xff\xff" + original[76:]):
            (private / abi).write_bytes(invalid)
            index["files"][abi] = hashlib.sha256(invalid).hexdigest()
            index_path.write_text(json.dumps(index))
            call("build", "--release", error="runtime")
        (private / abi).write_bytes(original)
        index["files"][abi] = hashlib.sha256(original).hexdigest()
        index_path.write_text(json.dumps(index))
        archive = next(n for n in index["files"] if n.endswith("/libcxcrt.a"))
        path = private / archive
        original = path.read_bytes()
        for symbol in (b"cxcrt_wait32\0", b"cxcrt_wake32\0", b"cxcrt_launch\0", b"cxcrt_join\0"):
            require(symbol in original, "missing synchronization runtime")
            invalid = original.replace(symbol, b"X" + symbol[1:], 1)
            path.write_bytes(invalid)
            index["files"][archive] = hashlib.sha256(invalid).hexdigest()
            index_path.write_text(json.dumps(index))
            call("build", "--release", error="runtime")
        index["files"][archive] = hashlib.sha256(original).hexdigest()
        index_path.write_text(json.dumps(index))
        path.write_bytes(original + b"\n")
        call("build", "--release", "--locked", error="runtime")
        index["files"][archive] = hashlib.sha256(path.read_bytes()).hexdigest()
        index_path.write_text(json.dumps(index))
        call("build", "--release", "--locked", error="locked")
        result = {"format": "cx-runtime-tests/1", "host": os.name, "passed": len(records),
                  "conditionVariable": has_waits, "latchBarrier": has_coordination,
                  "executableBytes": size, "stdExecutableBytes": std_size, "runtimeSha256": digest, "tests": records}
        if options.json:
            options.json.write_text(json.dumps(result, indent=2) + "\n")
        print("Runtime checks:", len(records), "passed, standalone executable:", size, "bytes")


if __name__ == "__main__":
    main()
