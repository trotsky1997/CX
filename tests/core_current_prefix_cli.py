#!/usr/bin/env python3
"""Build only CoreBase, install its component, run isolated header + module consumers."""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

p = argparse.ArgumentParser(description=__doc__)
p.add_argument("--source", required=True, type=Path)
p.add_argument("--cxc", required=True, type=Path)
p.add_argument("--cmake", required=True, type=Path)
p.add_argument("--out", required=True, type=Path)
p.add_argument("--collections", action="store_true",
               help="run the S02 cross-translation-unit concrete collections consumer")
a = p.parse_args()
repo, cxc, cmake = (x.resolve(strict=True) for x in (a.source, a.cxc, a.cmake))
a.out.mkdir(parents=True, exist_ok=True)
work = Path(tempfile.mkdtemp(prefix="core-prefix-", dir=a.out.resolve()))
print("evidence:", work, flush=True)
producer, consumer, prefix = (work / x for x in ("producer", "consumer", "installed"))
producer.mkdir(); consumer.mkdir()
(producer / "CMakeLists.txt").write_text(
    'cmake_minimum_required(VERSION 3.25)\nproject(core_producer LANGUAGES CXX)\n'
    'include("${CX_SOURCE}/cmake/CXCoreBase.cmake")\n')
(consumer / "CMakeLists.txt").write_text(
    'cmake_minimum_required(VERSION 3.25)\nproject(core_external LANGUAGES CXX)\n'
    'find_package(CXCoreBase CONFIG REQUIRED)\nadd_executable(external main.cpp)\n'
    'target_compile_definitions(external PRIVATE CX_CORE_HEADER_CONSUMER=1)\n'
    'target_link_libraries(external PRIVATE CX::Core)\n')
source = Path(__file__).parent
if a.collections:
    shutil.copyfile(source / "s02_collections_external.cpp", consumer / "main.cpp")
    shutil.copyfile(source / "s02_collections_bridge.cpp", consumer / "bridge.cpp")
    with (consumer / "CMakeLists.txt").open("a") as f:
        f.write("target_sources(external PRIVATE bridge.cpp)\n")
else:
    shutil.copyfile(source / "current_core_consumer.cpp", consumer / "main.cpp")
def run(label, argv, cwd=work):
    r = subprocess.run([str(x) for x in argv], cwd=cwd, capture_output=True, text=True, timeout=360)
    (work / (label + ".log")).write_text(r.stdout + r.stderr)
    if r.returncode:
        raise SystemExit(f"{label}: exited {r.returncode}\n{r.stdout[-2300:]}{r.stderr[-3200:]}\nevidence: {work}")
    print(label, "passed", flush=True)
    return r.stdout

common = [cmake, "-G", "Ninja", f"-DCMAKE_CXX_COMPILER={cxc}",
          "-DCMAKE_CXX_COMPILER_ARG1=--backend=gcc", "-DCMAKE_CXX_FLAGS=-O0 -g0"]
run("producer-configure", [*common, "-S", producer, "-B", work/"objects", f"-DCX_SOURCE={repo}"])
run("producer-build", [cmake, "--build", work/"objects", "--target", "cxcore", "-j1"])
run("producer-install", [cmake, "--install", work/"objects", "--component", "CXCoreBase", "--prefix", prefix])
run("consumer-configure", [*common, "-S", consumer, "-B", work/"external-build",
                           f"-DCMAKE_PREFIX_PATH={prefix}"])
run("consumer-build", [cmake, "--build", work/"external-build", "-j1"])
marker = "cx.core consumer: 42 / committed / redacted / owned"
if a.collections:
    marker = "collections: live=42 fifo=7,11 matrix=24 identity=42924 padding=-7,-9 owned=42"
assert marker in run("prefix-header-program", [work/"external-build"/"external"]).splitlines()
# The public package installs the module interface as source; compile it for the actual consuming ABI.
module = prefix/"share/cx/modules/core.cppm"
compile_flags = [cxc, "--backend=gcc", "-std=c++29", "-fmodules", "-I" + str(prefix/"include")]
run("prefix-interface", [*compile_flags, "-x", "c++", "-c", module, "-o", work/"interface.o"])
run("prefix-importer", [*compile_flags, "-c", consumer/"main.cpp", "-o", work/"importer.o"])
bridge = []
if a.collections:
    run("prefix-header-bridge", [cxc, "--backend=gcc", "-std=c++29", "-I" + str(prefix/"include"),
                                 "-c", consumer/"bridge.cpp", "-o", work/"bridge.o"])
    bridge = [work/"bridge.o"]
run("prefix-module-link", [cxc, "--backend=gcc", work/"importer.o", work/"interface.o", *bridge,
                           prefix/"lib/libcxcore.a", "-o", work/"module-program"])
assert marker in run("prefix-module-program", [work/"module-program"]).splitlines()
