#!/usr/bin/env python3
"""Build and run a fresh C++ user project with the two selected milestone tools."""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--cx", type=Path, required=True)
    ap.add_argument("--cxc", type=Path, required=True)
    ap.add_argument("--sdk", type=Path, required=True)
    ap.add_argument("--out", type=Path, required=True, help="parent for an isolated project and its evidence")
    ap.add_argument("--exec-trace", action="store_true", help="record only execve via strace on Linux")
    ap.add_argument("--core-source", type=Path,
                    help="also consume the checkout's real cx-core workspace package and named module")
    ns = ap.parse_args()
    cx, cxc, sdk = (p.resolve(strict=True) for p in (ns.cx, ns.cxc, ns.sdk))
    ns.out.mkdir(parents=True, exist_ok=True)
    root = Path(tempfile.mkdtemp(prefix="current-cx-cxc-", dir=ns.out.resolve()))
    project = root / "project"
    project.mkdir()
    (project / "cx.toml").write_text('[package]\nname="hello-current-tools"\nversion="0.1.0"\ncpp=23\n'
                                     '[toolchain]\ncompiler="cxc"\nchannel="preview"\n'
                                     '[native]\nkind="app"\noutput="hello-current-tools"\nmodules=false\nsources=["main.cpp"]\n')
    token = "CX + CXC: current toolchain is live"
    (project / "main.cpp").write_text('#include <cstdio>\nint main(){ std::puts("' + token + '"); }\n')
    selection = []
    if ns.core_source:
        core = ns.core_source.resolve(strict=True)
        # Preserve the real package manifest, module interface and implementation sources.
        # Only this temporary workspace is written; nothing is added to the developer's checkout.
        pkg = project / "packages" / "cx-core"
        pkg.mkdir(parents=True)
        shutil.copy2(core / "packages/cx-core/cx.toml", pkg / "cx.toml")
        shutil.copytree(core / "support", project / "support")
        consumer = project / "consumer"
        consumer.mkdir()
        manifest = ('[package]\nname="core-consumer"\nversion="0.1.0"\ncpp=29\n'
                    '[toolchain]\ncompiler="cxc"\nchannel="preview"\n'
                    '[dependencies]\ncx-core="workspace"\n'
                    '[native]\nkind="app"\noutput="core-consumer"\nmodules=true\nsources=["consumer/main.cpp"]\n')
        (consumer / "cx.toml").write_text(manifest)
        (project / "cx.toml").write_text('[workspace]\ndefault="core-consumer"\n[workspace.members]\n'
                                         'cx-core="packages/cx-core"\ncore-consumer="consumer"\n')
        token = "cx.core consumer: 42 / committed"
        (consumer / "main.cpp").write_text(
            'import cx.core;\nextern "C" int puts(const char *);\nint main(){\n'
            '  auto n = cx::try_div(84, 2); auto bad = cx::try_div(1, 0);\n'
            '  auto status = cx::side_effect_status_name(cx::SideEffectStatus::committed);\n'
            '  if (!n || *n != 42 || bad || status.size() != 9 || status[0] != \'c\') return 1;\n'
            '  puts("' + token + '");\n}\n')
        (project / "main.cpp").unlink()
        selection = ["-p", "core-consumer"]

    env = dict(os.environ, CX_ACTIVE_SDK=str(sdk), CX_CXC=str(cxc),
               PATH=str(sdk / "bin") + os.pathsep + os.environ.get("PATH", ""))

    def execute(label, argv):
        r = subprocess.run([str(x) for x in argv], cwd=project, env=env, capture_output=True,
                           text=True, timeout=240)
        (root / (label + ".stdout")).write_text(r.stdout)
        (root / (label + ".stderr")).write_text(r.stderr)
        if r.returncode:
            raise RuntimeError(f"{label} exited {r.returncode}; evidence: {root}\n{r.stderr}\n{r.stdout}")
        return r

    print(f"evidence: {root}", flush=True)
    cx_version = execute("cx-version", [cx, "--version"]).stdout.strip()
    cxc_version = execute("cxc-version", [cxc, "--version"]).stdout.strip()
    if ns.core_source:
        provider = execute("core-provider", [cx, "build", "-p", "cx-core", "--compiler", "cxc",
                                             "--offline", "-j2", "-v", "--json"])
        data = json.loads(provider.stdout)
        assert data.get("data", data).get("outputs", {}).get("cx-core"), f"no cx-core archive: {root}"
    argv = [cx, "build", *selection, "--compiler", "cxc", "--offline", "-j2", "-v", "--json"]
    if ns.exec_trace:
        tracer = shutil.which("strace")
        if not tracer:
            raise SystemExit("--exec-trace requires strace")
        argv = [tracer, "-f", "-qq", "-s", "256", "-e", "trace=execve",
                "-o", root / "build.execve", *argv]
    build = execute("build", argv)
    body = json.loads(build.stdout)
    report = body.get("data", body)
    assert report.get("outputs"), f"no linked output: {root}"
    # A given driver can report the same version string as a historical release.
    # The selected executable must occur in the compile *and* link operations.
    if ns.exec_trace:
        events = [line for line in (root / "build.execve").read_text().splitlines()
                  if f'execve("{cxc}",' in line]
        assert any('"-c"' in line for line in events), f"no compile by {cxc}: {root}"
        assert any('"-o"' in line and '"-c"' not in line for line in events), f"no link by {cxc}: {root}"
    run = execute("run", [cx, "run", *selection, "--compiler", "cxc", "--offline", "-j2"])
    assert token in run.stdout.splitlines(), (root, run.stdout, run.stderr)
    print(json.dumps({"cx": cx_version, "cxc": cxc_version, "program": token,
                      "driverExecTrace": ns.exec_trace, "evidence": str(root)}))


if __name__ == "__main__":
    main()