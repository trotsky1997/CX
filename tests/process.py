#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exercise CX's pipe, stdio, argv and child cleanup paths with a real compiled program."""
import argparse
import base64
import concurrent.futures
import json
import os
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

PROGRAM = r'''
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <csignal>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif
int main(int argc, char** argv) {
#ifdef _WIN32
    _setmode(_fileno(stdout),_O_BINARY);
    _setmode(_fileno(stderr),_O_BINARY);
    _setmode(_fileno(stdin),_O_BINARY);
#endif
    if(argc==1) return 8;
    switch(argv[1][0]) {
    case 'p': {
        if(argc!=5 || argv[2][0] || std::strcmp(argv[3],"a b\"c\\") || std::strcmp(argv[4],"--json")) return 77;
        int c;
        while((c=std::getchar())!=EOF) std::putchar(c);
        std::fputs("stderr",stderr);
        return 17;
    }
    case 's': std::raise(SIGTERM); return 71;
    case 'x': return 0;
    case 'c': {
        auto v=std::getenv("CX_CHILD_TEST");
        if(!v) return 77;
        std::fputs(v,stdout);
        return 0;
    }
    }
    static char part[65536];
    // Interleave enough stdout and stderr data to fill both OS pipes.
    for(int i=0;i<256;++i) {
        std::memset(part,'a'+i%24,sizeof part);
        if(argv[1][0]!='e')std::fwrite(part,1,sizeof part,stdout);
        if(argv[1][0]!='o')std::fwrite(part,1,sizeof part,stderr);
    }
    if(argv[1][0]=='o')std::putchar('Z');
    if(argv[1][0]=='e')std::fputc('Z',stderr);
}
'''


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", type=Path, required=True)
    parser.add_argument("--work", type=Path, required=True)
    opts = parser.parse_args()
    exe = str(opts.cx.resolve(strict=True))
    opts.work.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(dir=opts.work, prefix="cx streams ") as temp:
        cwd = Path(temp)
        (cwd/"echo.cpp").write_text(PROGRAM, encoding="utf-8")

        def run(*args, data=b"", status=0, raw=False):
            options = [] if raw else ["--json"]
            result = subprocess.run([exe, "run", "echo.cpp", *options, "--", *args],
                                    input=data, cwd=cwd, capture_output=True, timeout=180,
                                    env=dict(os.environ, CX_CHILD_TEST="inherited value"))
            if result.returncode != status:
                raise ValueError((result.returncode, result.stdout[:500], result.stderr[:500]))
            if raw:
                return result
            return json.loads(result.stdout)

        assert run("x")["exitCode"] == 0
        args = ["p", "", 'a b"c\\', "--json"]
        payload = bytes(range(256)) * 1024
        value = run(*args, data=payload, status=17)
        assert value["stderr"] == "stderr" and value["stdoutEncoding"] == "base64"
        assert base64.b64decode(value["stdout"], validate=True) == payload
        value = run(*args, data=payload, status=17, raw=True)
        assert value.stdout == payload and value.stderr.endswith(b"stderr")
        value = run("b")
        expected = b"".join(bytes([97+i%24]) * 65536 for i in range(256))
        assert value["stdout"].encode() == value["stderr"].encode() == expected
        for arg, tag in [("o", "stdout"), ("e", "stderr")]:
            failure = run(arg, status=1)["error"]
            assert failure["code"] == "capture" and tag in failure["message"], failure
        if os.name != "nt":
            assert run("s", status=143)["exitCode"] == 143
        # Independent source roots allow concurrent CX processes without a project lock.
        def concurrent_run(n):
            sub = cwd / f"copy-{n}"
            sub.mkdir()
            (sub/"test.cpp").write_text(PROGRAM, encoding="utf-8")
            result = subprocess.run([exe, "run", "test.cpp", "--json", "--", "c"],
                                    cwd=sub, capture_output=True, timeout=180,
                                    env=dict(os.environ, CX_CHILD_TEST=f"inherited {n}"))
            if result.returncode or json.loads(result.stdout)["stdout"] != f"inherited {n}":
                raise ValueError((n, result.stdout[:500], result.stderr[:500]))
        with concurrent.futures.ThreadPoolExecutor(max_workers=4) as pool:
            list(pool.map(concurrent_run, range(6)))
    print("Binary stdin, argv, split streams, both 16 MiB limits, exit status and 6 concurrent runs passed")


if __name__ == "__main__":
    main()
