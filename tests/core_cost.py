# SPDX-License-Identifier: Apache-2.0
"""GCC consumer costs for tests/core_api.py. Each build has a fresh memory meter."""
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parents[1]
WIN = os.name == "nt"
FLAGS = ["-std=c++23", "-pthread", "-O2", "-DNDEBUG"]

STD_LOOKUP = """#include <array>
#include <optional>
std::optional<int> lookup(const std::array<int, 100>& table, int raw) {
    if (raw < 0 || raw >= 100) return {};
    return table[static_cast<std::size_t>(raw)];
}
"""
# Same valid decimal fixture and resulting backup, not a general JSON parser.
STD_FULL = """#include <filesystem>
#include <fstream>
#include <iostream>
int main() {
    std::ifstream in("port.json");
    int port;
    if (!(in >> port) || port < 1 || port > 65535) return 1;
    if (!std::filesystem::copy_file("port.json", "port.backup")) return 2;
    std::cout << port << '\\n';
}
"""


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def memory_meter():
    if not WIN:
        import resource
        return lambda: resource.getrusage(resource.RUSAGE_CHILDREN).ru_maxrss * 1024

    # Put this short-lived build worker in a nested job before starting
    # g++. Measuring the driver alone would miss cc1plus and the linker.
    import ctypes as c

    class JobLimits(c.Structure):
        _fields_ = [("times", c.c_int64 * 2), ("flags", c.c_uint32),
                    ("working_set", c.c_size_t * 2), ("processes", c.c_uint32),
                    ("affinity", c.c_size_t), ("classes", c.c_uint32 * 2),
                    ("io_counters", c.c_uint64 * 6), ("limits", c.c_size_t * 2),
                    ("peak_process", c.c_size_t), ("peak_job", c.c_size_t)]

    kernel = c.WinDLL("kernel32", use_last_error=True)
    kernel.CreateJobObjectW.restype = c.c_void_p
    job = c.c_void_p(kernel.CreateJobObjectW(None, None))
    if not job or not kernel.AssignProcessToJobObject(job, c.c_void_p(-1)):
        raise c.WinError(c.get_last_error())

    def peak():
        limits = JobLimits()
        if not kernel.QueryInformationJobObject(job, 9, c.byref(limits), c.sizeof(limits), None):
            raise c.WinError(c.get_last_error())
        return limits.peak_process

    return peak


def build(plan):
    peak = memory_meter()
    start = time.perf_counter_ns()
    cache = Path("inputs.json")
    before = json.loads(cache.read_bytes()) if cache.exists() else {}
    current = {}
    ran = []
    for target, inputs, commands in plan:
        # Fixed graph of this fixture only. Hash the actual input bytes,
        # including SDK headers and any imported module artifacts.
        key = [commands, [digest(Path(p)) for p in inputs]]
        if before.get(target) != key or not Path(target).is_file():
            for command in commands:
                subprocess.run(command, check=True, stdout=subprocess.DEVNULL)
            ran.append(target)
        current[target] = key
    if current != before:
        cache.write_text(json.dumps(current))
    return dict(build_ns=time.perf_counter_ns() - start, peak_bytes=peak(), rebuilt=ran)


def dependencies(binary):
    if not WIN:
        text = subprocess.check_output(["ldd", binary], text=True)
        if "not found" in text:
            raise RuntimeError(text)
        return sorted({Path(row.split()[0]).name for row in text.splitlines() if row.strip()})

    # Follow private PE imports recursively, stopping at the Windows ABI.
    system = Path(os.environ["SystemRoot"]) / "System32"
    search = [binary.parent, system, *map(Path, os.get_exec_path())]
    seen, pending = set(), [binary]
    while pending:
        text = subprocess.check_output(["objdump", "-p", pending.pop()], text=True, errors="replace")
        for dll in re.findall(r"dll name:\s*(\S+)", text.lower()):
            if dll in seen:
                continue
            seen.add(dll)
            if dll.startswith(("api-ms-", "ext-ms-")):
                continue
            path = next((d / dll for d in search if (d / dll).is_file()), None)
            if not path:
                raise RuntimeError("unresolved DLL: " + dll)
            if path.parent != system:
                pending.append(path)
    if not seen:
        raise RuntimeError("no PE imports found for " + str(binary))
    return sorted(seen)


def measure(cxx, base, work):
    support = base.resolve() / "support"
    lookup = (ROOT / "examples/core/lookup.cpp").read_text()
    full = re.search(r"```cpp\n(.*?)```", (ROOT / "docs/core-api.md").read_text(encoding="utf-8"), re.S)[1]
    cases = {"empty": "int main() {}\n",
             "std_lookup": STD_LOOKUP + lookup[lookup.index("int main()"):],
             "lookup": lookup,
             "module": lookup.replace("#include <cx/core/bounded.hpp>\n#include <array>", "import cx.core;"),
             "std_full": STD_FULL, "full": full}
    if "import cx.core;" not in cases["module"]:
        raise RuntimeError("lookup fixture did not switch to a module import")
    results = {}
    for name, source in cases.items():
        folder = work.resolve() / name
        folder.mkdir()
        main = folder / "main.cpp"
        main.write_text(source, encoding="utf-8")
        binary = folder / ("app.exe" if WIN else "app")
        flags = [cxx, *FLAGS]
        headers = []
        plan = []
        if name in ("lookup", "module", "full"):
            flags.extend(["-I", str(support)])
            headers = [str(support / "cx/core" / (part + ".hpp")) for part in ("scalar", "bounded")]
        if name == "full":
            headers += [str(support / "cx/core" / (part + ".hpp")) for part in ("io", "model")]
            headers.append(str(base.resolve() / "third_party/include/nlohmann/json.hpp"))
        objects = ["main.o"]
        if name == "module":
            flags.append("-fmodules-ts")
            header, module = str(support / "cx/core.hpp"), str(support / "cx/core.cppm")
            plan.append(["core.o", [*headers, header, module, str(support / "cx/core/memory.hpp")],
                         [[*flags, "-x", "c++-header", header],
                          [*flags, "-x", "c++", "-c", module, "-o", "core.o"]]])
            objects.append("core.o")
            headers = ["gcm.cache/cx.core.gcm"]
        plan += [["main.o", ["main.cpp", *headers], [[*flags, "-c", "main.cpp", "-o", "main.o"]]],
                 [binary.name, objects, [[*flags, *objects, "-o", binary.name]]]]
        (folder / "port.json").write_bytes(b"443")
        samples = {}
        for stage in ("cold", "warm", "edited"):
            if stage == "edited":
                main.write_text(source.replace("int main() {", "int main() { volatile int edit = 1; (void)edit;"),
                                encoding="utf-8")
            raw = subprocess.check_output([sys.executable, Path(__file__).resolve(), "--worker"],
                                          input=json.dumps(plan).encode(), cwd=folder, timeout=240)
            sample = json.loads(raw)
            expected = {"cold": [task[0] for task in plan], "warm": [], "edited": ["main.o", binary.name]}
            if sample["rebuilt"] != expected[stage]:
                raise RuntimeError((name, stage, sample))
            backup = folder / "port.backup"
            backup.unlink(missing_ok=True)
            start = time.perf_counter_ns()
            output = subprocess.check_output([binary], cwd=folder, timeout=30)
            sample.update(run_ns=time.perf_counter_ns() - start, bytes=binary.stat().st_size,
                          source_sha256=digest(main), executable_sha256=digest(binary))
            if name.endswith("full") and (output.strip() != b"443" or backup.read_bytes() != b"443"):
                raise RuntimeError("invalid backup: " + name)
            if stage == "cold":
                imports = dependencies(binary)
                if name in ("empty", "lookup", "module"):
                    symbols = subprocess.check_output(["nm", "-C", binary], text=True, errors="replace")
                    if any(s in symbols for s in ("nlohmann::", "cx::core::async::", "cx::core::File::",
                                                  "cx::core::json::", "cx::core::transfer(")):
                        raise RuntimeError("unused feature in " + name)
            samples[stage] = sample
        results[name] = {"dependencies": imports, "flags": flags[1:], "samples": samples}
    baseline = set(results["std_lookup"]["dependencies"] + results["std_full"]["dependencies"])
    for name in ("empty", "lookup", "module"):
        extra = set(results[name]["dependencies"]) - baseline
        if extra:
            raise RuntimeError(f"unexpected dependencies in {name}: {sorted(extra)}")
    return {"compiler": cxx, "target": subprocess.check_output([cxx, "-dumpmachine"], text=True).strip(),
            "json_header_sha256": digest(base / "third_party/include/nlohmann/json.hpp"),
            "cache": "fixture input hashes, fresh build directory, OS page cache not flushed",
            "peak": ("peak process commit in worker job (including worker)" if WIN else
                     "maximum child RSS including compiler descendants"),
            "dependencies": "PE imports to Windows ABI" if WIN else "ldd closure", "cases": results}


if __name__ == "__main__":
    if sys.argv[1:] != ["--worker"]:
        raise SystemExit("Run tests/core_api.py --bench")
    print(json.dumps(build(json.load(sys.stdin))))
