#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Verify JSON process stream bytes using one native stdio echo program.

Optionally compare a baseline CX against the candidate using the same owned
project/cache. Windows stdio is explicitly binary to preserve byte payloads.
Requires jsonschema in the selected Python environment, a CX host and CXC SDK.
"""
import argparse
import base64
import hashlib
import json
import os
from pathlib import Path
import subprocess
import tempfile

import jsonschema


ROOT = Path(__file__).resolve().parents[1]
SOURCE = r"""#include <cstdio>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif
int main() {
#ifdef _WIN32
    if (_setmode(_fileno(stdin), _O_BINARY) == -1 ||
        _setmode(_fileno(stdout), _O_BINARY) == -1 ||
        _setmode(_fileno(stderr), _O_BINARY) == -1) return 90;
#endif
    int ch;
    while ((ch = std::getchar()) != EOF) {
        if (std::putchar(ch) == EOF || std::fputc(ch, stderr) == EOF) return 91;
    }
    if (std::ferror(stdin) || std::fflush(stdout) || std::fflush(stderr)) return 92;
    return 17;
}
"""
CASES = [
    ("unicode-and-nul", b"A\0" + "小满🚀".encode("utf-8"), "utf-8"),
    ("invalid-and-truncated", b"\xff\0\xf0\x9f", "base64"),
    ("empty", b"", "utf-8"),
]


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", required=True, type=Path)
    parser.add_argument("--cxc", required=True, type=Path)
    parser.add_argument("--baseline", type=Path)
    parser.add_argument("--schema", type=Path, default=ROOT / "schema/automation.schema.json")
    parser.add_argument("--work", type=Path)
    parser.add_argument("--out", required=True, type=Path)
    args = parser.parse_args()
    cx = args.cx.resolve(strict=True)
    baseline = args.baseline.resolve(strict=True) if args.baseline else None
    cxc = args.cxc.resolve(strict=True)
    sdk = cxc.parent.parent
    work = args.work or Path(tempfile.mkdtemp(prefix="cx-process-encoding-"))
    # Refuse an occupied explicit fixture directory instead of changing user
    # files or silently compiling a project inherited from an earlier run.
    if args.work:
        work.mkdir(parents=True)
    work = work.resolve(strict=True)
    assert not (work / "echo.cpp").exists()
    source = work / "echo.cpp"
    source.write_text(SOURCE, encoding="utf-8", newline="\n")
    front = next((sdk / "libexec/gcc").glob("*/*/cc1plus" + (".exe" if os.name == "nt" else "")))
    pin_files = [cx, cxc, front, sdk / "share/cxc/sdk.json", source, args.schema]
    if baseline:
        pin_files.append(baseline)
    pins = {str(p.resolve(strict=True)): sha(p) for p in pin_files}
    validator = jsonschema.Draft202012Validator(json.loads(args.schema.read_bytes()))
    env = {k: v for k, v in os.environ.items() if not k.startswith("CX_") and k not in
           ("CPATH", "CPLUS_INCLUDE_PATH", "C_INCLUDE_PATH", "LIBRARY_PATH",
            "COMPILER_PATH", "GCC_EXEC_PREFIX", "LD_PRELOAD", "PYTHONPATH", "PYTHONHOME")}
    env.update(CX_CXC=str(cxc), NO_COLOR="1", PYTHONDONTWRITEBYTECODE="1")
    for key in ("HOME", "USERPROFILE", "XDG_CACHE_HOME", "TEMP", "TMP", "TMPDIR",
                "CX_MODULE_CACHE", "CX_SDK_STORE", "CX_TARGET_STORE"):
        path = work / "environment" / key.lower()
        path.mkdir(parents=True)
        env[key] = str(path)
    if os.name == "nt":
        env["PATH"] = os.pathsep.join([str(cxc.parent), str(cx.parent),
                                       str(Path(os.environ["SystemRoot"]) / "System32")])
    else:
        env.update(PATH="/usr/bin:/bin", CX_LINUX_MODE="host-glibc",
                   LD_LIBRARY_PATH=str(sdk / "lib64"))
    report = {"format": "cx.process-encoding/1", "ok": False, "platform": os.name,
              "work": str(work), "pins": pins, "calls": [],
              "scope": "Three byte payloads and two captured channels through one small native user program. Optional baseline shares its cache; no full process/compiler/bootstrap matrix."}
    def save():
        args.out.parent.mkdir(parents=True, exist_ok=True)
        args.out.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    observed = {}
    hosts = [("baseline", baseline)] if baseline else []
    hosts.append(("candidate", cx))
    try:
        for label, host in hosts:
            for name, payload, encoding in CASES:
                argv = [str(host), "run", str(source), "--json"]
                result = subprocess.run(argv, cwd=work, env=env, input=payload,
                                        capture_output=True, timeout=120)
                row = {"producer": label, "case": name, "argv": argv, "cwd": str(work),
                       "exit": result.returncode, "stdinBase64": base64.b64encode(payload).decode(),
                       "stdout": result.stdout.decode("utf-8"),
                       "stderr": result.stderr.decode("utf-8", errors="replace")}
                report["calls"].append(row)
                save()
                assert result.returncode == 17, row
                event = json.loads(row["stdout"])
                validator.validate(event)
                assert event["format"] == "cx-process/1" and event["exitCode"] == 17
                assert event["status"] == "failed" and event["ok"] is False
                assert event["compiler"]["driverSha256"] == pins[str(cxc)]
                assert event["compiler"]["frontendSha256"] == pins[str(front.resolve())]
                for stream in ("stdout", "stderr"):
                    assert event[stream + "Encoding"] == encoding, row
                    decoded = (event[stream].encode("utf-8") if encoding == "utf-8" else
                               base64.b64decode(event[stream], validate=True))
                    assert decoded == payload, row
                normalized = {k: v for k, v in event.items() if k not in ("elapsedMs", "build")}
                if label == "baseline":
                    observed[name] = normalized
                elif baseline:
                    assert normalized == observed[name], row
                row["passed"] = True
                save()
                print(label, name, "passed", flush=True)
        assert all(sha(Path(p)) == pin for p, pin in pins.items())
        report.update(ok=True, schemaValidated=len(report["calls"]),
                      streamPayloadsChecked=2 * len(report["calls"]), inputsUnchanged=True,
                      baselineSemanticsPreserved=bool(baseline))
    except Exception as error:
        report["failure"] = repr(error)
        raise
    finally:
        save()


if __name__ == "__main__":
    main()
