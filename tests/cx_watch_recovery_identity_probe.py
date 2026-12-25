"""Diagnose ordinary local recovery launcher identity; not shipped watch acceptance."""
import argparse
import json
import os
from pathlib import Path
import selectors
import subprocess
import tempfile

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--recovery",type=Path,required=True)
    p.add_argument("--sdk",type=Path,required=True)
    p.add_argument("--official-only",action="store_true")
    args=p.parse_args()
    recovery=args.recovery.resolve(strict=True)
    sdk=args.sdk.resolve(strict=True)
    packaged=sdk/"bin/cx"
    loader=(sdk/"sdk/usr/lib/ld-linux-x86-64.so.2").resolve(strict=True)
    # Normal supported launch, not a replacement or path override. The explicit
    # host-glibc choice here applies only to this version preflight child.
    with tempfile.TemporaryDirectory(prefix="cx-recovery-identity-") as root:
        root=Path(root)
        for mode in ("host-glibc",):
            result=subprocess.run([str(packaged),"--version"],cwd=root,
                env={**os.environ,"CX_LINUX_MODE":mode},capture_output=True,text=True,timeout=20)
            print("normal shipped launcher",mode,result.returncode,result.stdout,result.stderr,flush=True)
        (root/"cx.toml").write_text('''[package]
name="recovery-identity"
cpp=29
[native]
kind="test"
sources=["main.cpp"]
''')
        (root/"main.cpp").write_text("int main(){return 0;}\n")
        if args.official_only:
            # The older packaged seed is NOT evidence of fresh v17 support;
            # use a nonmatching selector solely to observe the actual loaded image.
            with tempfile.TemporaryFile(mode="w+b") as errors:
                child=subprocess.Popen([str(packaged),"--json","test","--watch","--offline","--case","never-matches"],
                    cwd=root,env={**os.environ,"CX_LINUX_MODE":"host-glibc"},stdout=subprocess.PIPE,stderr=errors,text=True)
                try:
                    with selectors.DefaultSelector() as ready:
                        ready.register(child.stdout,selectors.EVENT_READ)
                        assert ready.select(timeout=20),"official seed produced no iteration"
                        line=child.stdout.readline()
                        assert line,"official seed exited before iteration"
                    actual=Path(os.readlink(f"/proc/{child.pid}/exe")).resolve(strict=True)
                    expected=(sdk/"sdk/usr/lib/cx/bin/cx").resolve(strict=True)
                    print("owned official seed proc image",actual,"matches shipped binary",actual==expected,line,flush=True)
                    assert actual==expected
                finally:
                    if child.poll() is None:
                        child.terminate()
                    try:
                        extra,_=child.communicate(timeout=15)
                    except subprocess.TimeoutExpired:
                        child.kill()
                        child.communicate()
                        raise
                    errors.seek(0)
                    print("owned seed process output/exit",child.returncode,extra,errors.read().decode(errors="replace"),flush=True)
            return
        with tempfile.TemporaryFile(mode="w+b") as errors:
            child=subprocess.Popen([str(recovery),"--json","test","--watch","--offline"],cwd=root,
                stdout=subprocess.PIPE,stderr=errors,text=True)
            try:
                with selectors.DefaultSelector() as ready:
                    ready.register(child.stdout,selectors.EVENT_READ)
                    assert ready.select(timeout=20),"owned recovery process produced no iteration"
                    line=child.stdout.readline()
                    assert line,"owned process exited before iteration"
                result=json.loads(line)
                # Inspect only the process we just spawned; do not read its
                # environment, other processes, or credentials.
                image=Path(os.readlink(f"/proc/{child.pid}/exe")).resolve(strict=True)
                print("owned actual recovery proc image",image,"matches declared SDK loader",image==loader,flush=True)
                print("actual recovery first iteration",line,flush=True)
                assert image==loader,"recovery identity is not the expected loader"
                assert result["error"]["code"]=="watch" and result["steps"]==[]
            finally:
                if child.poll() is None:
                    child.terminate()
                try:
                    extra,_=child.communicate(timeout=15)
                except subprocess.TimeoutExpired:
                    child.kill()
                    child.communicate()
                    raise
                errors.seek(0)
                print("owned process output/exit",child.returncode,extra,errors.read().decode(errors="replace"),flush=True)
        print("actual recovery identity diagnosis; normal product watch remains unverified")
if __name__=="__main__":
    main()
