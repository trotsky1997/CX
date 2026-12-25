#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Execute both language versions of the documented native case recipe."""
import argparse
import json
import os
from pathlib import Path
import re
import shlex
import subprocess
import tempfile

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--cx", required=True, type=Path)
    p.add_argument("--sdk", required=True, type=Path)
    p.add_argument("--manual", type=Path, default=Path(__file__).resolve().parents[1] / "manual")
    args = p.parse_args()
    cx, sdk, manual = args.cx.resolve(), args.sdk.resolve(), args.manual.resolve()
    env = {**os.environ, "NO_COLOR": "1", "CX_ACTIVE_SDK": str(sdk), "CX_LINUX_MODE": "host-glibc",
           "PATH": str(sdk / "bin") + os.pathsep + os.environ.get("PATH", "")}
    for page, title in (("checks.mdx", "## Try two named native test cases"),
                        ("zh/checks.mdx", "## 实际选择两个命名原生用例")):
        text = (manual / page).read_text()
        section = text.split(title,1)[1].split("\n## ",1)[0]
        snippets = re.findall(r"^```(?:toml|cpp) (cx\.toml|main\.cpp)\n(.*?)^```$",section,re.M|re.S)
        assert len(snippets) == 2
        script = re.search(r"^```bash\n(.*?)^```$",section,re.M|re.S).group(1)
        lines = [line for line in script.splitlines() if line.strip()]
        assert len(lines) == 3
        with tempfile.TemporaryDirectory(prefix="cx-manual-cases-") as temp:
            project = Path(temp)
            for name, contents in snippets:
                (project / name).write_text(contents)
            def run(line, status=0):
                tokens = shlex.split(line)
                assert tokens[0] == "cx"
                result = subprocess.run([str(cx),*tokens[1:]],cwd=project,env=env,
                                        capture_output=True,text=True,timeout=120)
                if status == 0:
                    assert result.returncode == 0, (page,line,result.stdout,result.stderr)
                else:
                    assert result.returncode != 0, (page,line,result.stdout,result.stderr)
                return json.loads(result.stdout)
            listed = run(lines[0])
            good,bad = "case-demo/pass","case-demo/fail"
            assert listed["format"] == "cx-test-list/1"
            assert listed["available"] == listed["selected"] == 2 and set(listed["cases"]) == {good,bad}
            assert listed["cases"][good]["arguments"] == ["ok"]
            assert listed["cases"][bad]["arguments"] == ["bad"]
            passed = run(lines[1])
            assert passed["passed"] == 1 and passed["failed"] == 0 and set(passed["cases"]) == {good}
            assert passed["cases"][good]["status"] == 0
            failed = run(lines[2],status=1)
            assert failed["passed"] == 0 and failed["failed"] == 1 and set(failed["cases"]) == {bad}
            assert failed["cases"][bad]["status"] == 7
            print(f"{page}: actual documented list and exact-case pass/fail commands verified")

if __name__ == "__main__":
    main()
