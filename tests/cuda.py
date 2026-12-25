#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exercise CX with real NVIDIA tools. The trainer itself is entirely C++."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile


def require(ok, *evidence):
    if not ok:
        raise RuntimeError(str(evidence)[:1450])


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--cx", required=True, type=Path)
    ap.add_argument("--arch", default="89")
    ap.add_argument("--work", required=True, type=Path)
    ap.add_argument("--json", type=Path)
    args = ap.parse_args()
    cx = args.cx.resolve(strict=True)
    args.work.mkdir(exist_ok=True, parents=True)
    checks = []
    with tempfile.TemporaryDirectory(dir=args.work) as directory:
        root = Path(directory).resolve()
        folder = root / "demo"

        def run(*cmd, cwd=folder, code=None, **env):
            proc = subprocess.run([cx, "--json", *cmd], cwd=cwd, env={**os.environ, **env},
                                  text=True, capture_output=True, timeout=240)
            try:
                d = json.loads(proc.stdout)
            except ValueError as exc:
                raise RuntimeError((cmd, proc.stderr[-500:], proc.stdout[:250])) from exc
            require((proc.returncode != 0) == bool(code), cmd, proc.stderr[-300:], str(d)[:770])
            if code:
                require(d.get("error", {}).get("code") == code, cmd, d)
            if "stdout" in d:
                d["stdout"] = d["stdout"].replace("\r\n", "\n")
            checks.append({"args": list(cmd), "exit": proc.returncode, "expectedError": code})
            return d

        gpu = ("--cuda-arch", args.arch, "--cublas", "--cudnn")
        probed = run("backend", "cuda", "probe", *gpu, cwd=root)
        require(probed["device"]["kernelResult"] == 42 and probed["schema"] == "cx.cuda/1" and
                probed["action"] == "probe" and probed["ok"], probed)
        if os.name == "nt":
            require(probed["deviceCompiler"] == "clang-mingw" and
                    "math-bridge" in probed["components"] and "libdevice" in probed["components"] and
                    probed.get("linker") == "ld.lld" and "ld.lld" in probed["components"] and
                    probed.get("cxxHeaders") == probed["linkerDriver"]["engineVersion"], probed)
            run("backend", "cuda", "info", code="cuda", cwd=root, CX_CUDA_CLANG=str(root / "absent.exe"))
            run("backend", "cuda", "info", code="cuda", cwd=root, CCC_OVERRIDE_OPTIONS="-std=c++17")
            run("backend", "cuda", "info", code="cuda", cwd=root, CX_CUDA_HOST=str(cx))
        else:
            require(probed["deviceCompiler"] == "nvcc", probed)
        run("backend", "cuda", "info", code="cuda", cwd=root, NVCC_CCBIN="/usr/bin/g++")
        run("backend", "cuda", "info", "--cuda-arch", "80,arch=anything", code="cuda", cwd=root)
        run("backend", "cuda", "info", "--cuda-arch", "999", code="cuda", cwd=root)
        run("backend", "cuda", "info", *gpu, code="cuda", cwd=root, CUDNN_ROOT=str(root))
        run("backend", "cuda", "info", code="cuda", cwd=root, NVCC_APPEND_FLAGS="-g")
        run("new", "no", "--cuda", code="safety", cwd=root)
        require(not (root / "no").exists(), "failed new left output")
        run("new", "demo", "--safety", "legacy", *gpu, cwd=root)
        cfg = folder / "cx.toml"
        before = cfg.read_text()
        pin = run("toolchain", "pin", "cxc")
        require(pin["compiler"]["cuda"]["sha256"] == probed["sha256"], pin)
        lock = run("lock", "--offline")
        require(lock["compiler"]["cuda"]["sha256"] == probed["sha256"], lock)
        run("check", "--offline", "--locked")
        run("check", "--strict", code="safety")
        command = ("run", "--release", "--offline", "--locked")
        initial = run(*command)
        require(initial["stdout"] == "42\n" and initial["build"]["compiled"] == 1, initial)
        warm = run(*command)
        require(warm["build"]["cached"] == 1 and
                all(link["status"] == "cached" for link in warm["build"]["linkDetails"].values()), warm)
        cfg.write_text(before.replace("[cuda]", "[cuda]\nfast-math = true"))
        run(*command, code="locked")
        cfg.write_text(before)
        cu = folder / "src/main.cu"
        run("run", "demo/src/main.cu", "--cuda-arch", args.arch, "--offline", cwd=root)
        src = folder / "src"
        cu.rename(src / "kernel.cu")
        main = src / "main.cpp"
        main.write_text('#include <cstdio>\nextern "C" int device();\n'
                        'int main(){std::printf("%d\\n", device());return 0;}\n')
        header = src / "kernel.cuh"
        header.write_text("#define COEFFICIENT 2\n")
        op = src / "kernel.cu"
        op.write_text('#include "kernel.cuh"\n#include <cuda_runtime.h>\n'
                      '__global__ void k(int* a){ *a=COEFFICIENT * 21; }\n'
                      'extern "C" int device(){int *p=nullptr,x=0;'
                      'if(cudaMalloc(&p,sizeof(x))!=cudaSuccess)return -1;'
                      'k<<<1,1>>>(p); if(cudaMemcpy(&x,p,sizeof(x),cudaMemcpyDeviceToHost)!=cudaSuccess)return -2;'
                      'cudaFree(p);return x;}\n')
        both = run(*command)
        require(both["build"]["compiled"] == 2 and both["stdout"] == "42\n", both)
        header.write_text("#define COEFFICIENT 3\n")
        edited = run(*command)
        require(edited["build"]["compiled"] == 1 and edited["build"]["cached"] == 1 and
                edited["stdout"] == "63\n", edited)
        # A change visible only on the device must invalidate the CUDA unit.
        # An additional target catches drivers which only report the first arch.
        host_only, device_only, second = [src / (n + ".cuh") for n in ("host", "device", "second")]
        host_only.write_text("// host\n")
        device_only.write_text("// device\n")
        second.write_text("// extra architecture\n")
        extra = "80" if args.arch.removeprefix("sm_") != "80" else "86"
        dual = before.replace("architectures = [", f'architectures = ["{extra}",')
        require(dual != before, before)
        cfg.write_text(dual)
        op.write_text(('#if !defined(__CUDA_ARCH__)\n#include "host.cuh"\n'
                       f'#elif __CUDA_ARCH__ == {extra}0\n#include "second.cuh"\n'
                       '#else\n#include "device.cuh"\n#endif\n') + op.read_text())
        run("lock", "--offline")
        require(run(*command)["stdout"] == "63\n", "mixed architectures")
        require(run(*command)["build"]["cached"] == 2, "multi-architecture cache miss")
        for dep in (host_only, device_only, second):
            dep.write_text("// changed " + dep.name + "\n")
            changed = run(*command)
            require(changed["build"]["compiled"] == changed["build"]["cached"] == 1 and
                    changed["stdout"] == "63\n", dep, changed)
        cfg.write_text(before)
        run("lock", "--offline")
        op = op.rename(src / "two words.cu")
        require(run(*command)["stdout"] == "63\n", "CUDA source with spaces")
        require(run(*command)["build"]["cached"] == 2, "cache for escaped CUDA depfiles")
        # Objects from both compilers exchange an owning string and an exception.
        with op.open("a") as f:
            f.write('\n#include <stdexcept>\n#include <string>\n'
                    'std::string answer(std::string input){return input + " owned by the host";}\n'
                    'void raise_error(){throw std::runtime_error("expected");}\n')
        main.write_text('#include <cstdio>\n#include <stdexcept>\n#include <string>\n#include <typeinfo>\n'
                        'std::string answer(std::string);\nvoid raise_error();\n'
                        'int main() { auto v=answer(std::string(96,\'X\'));'
                        'if(v!=std::string(96,\'X\')+" owned by the host")return 1;'
                        'try{raise_error();}catch(const std::exception& e){'
                        'if(typeid(e)!=typeid(std::runtime_error)||std::string(e.what())!="expected")return 2;'
                        'std::puts("caught");return 0;}return 3;}\n')
        require(run(*command)["stdout"] == "caught\n", "mixed object exceptions and RTTI")
        header.write_text("#error device-check-failed\n")
        run("check", "--offline", code="compiler")
        header.write_text("#define COEFFICIENT 2\n")
        (src / "main.cu").write_text("int main() { return 0; }\n")
        run("build", "--offline", code="entry")
        cfg.write_text(before.split("[cuda]")[0] + '\n[safety]\nmode="legacy"\n')
        (src / "main.cu").unlink()
        run("build", "--offline", code="cuda")
    record = {"schema": "cx.cuda.tests/1", "device": probed["device"], "nvcc": probed["nvcc"],
              "deviceCompiler": probed["deviceCompiler"], "hostVersion": probed["hostVersion"],
              "cudnn": probed["cudnn"], "passed": len(checks), "tests": checks}
    if args.json:
        args.json.write_text(json.dumps(record, indent=2) + "\n")
    print("CUDA checks passed", record["passed"])


if __name__ == "__main__":
    main()
