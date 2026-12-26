#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Pure observer/mutation controls; no production result represented."""
from pathlib import Path
import tempfile
import unittest

from s26_native_increment_observe import same_size_time_edit,native_trace,expected_trace


class IncrementObserver(unittest.TestCase):
    def test_actual_equal_size_and_timestamp_edit(self):
        with tempfile.TemporaryDirectory() as tmp:
            p=Path(tmp)/"input.hpp"
            p.write_bytes(b"#define TEST 42\n")
            initial=p.stat()
            self.assertEqual(same_size_time_edit(p,b"42",b"17"),b"#define TEST 42\n")
            self.assertEqual(p.stat().st_size,initial.st_size)
            self.assertEqual(p.stat().st_mtime_ns,initial.st_mtime_ns)
            self.assertEqual(p.read_bytes(),b"#define TEST 17\n")

    def test_process_reuse_no_fabricated_compile(self):
        root=Path("/task");cx=Path("/tool/cx");cxc=Path("/sdk/bin/cxc")
        prefix='1 execve("/tool/cx", ["/tool/cx", "--offline"], 0x0) = 0\n'
        reused=prefix+'2 execve("/task/increment", ["/task/increment"], 0x0) = 0'
        expected_trace(native_trace(reused,cx,cxc,root),[],0,1)
        compilation=('\n3 execve("/sdk/bin/cxc", ["/sdk/bin/cxc", "-c", "--backend=native", '
                     '"--compile-device=cpu", "--sysroot=/sdk/sysroot", "/task/main.cpp", "-o", "/task/main.o"], 0x0) = 0')
        with self.assertRaises(AssertionError):expected_trace(native_trace(reused+compilation,cx,cxc,root),[],0,1)
        for bad in (reused+'\n3 execve("/usr/bin/gcc", ["gcc"], 0x0) = 0',
                    reused+'\n3 connect(3, {sa_family=AF_INET}, 16) = -1'):
            with self.assertRaises(AssertionError):native_trace(bad,cx,cxc,root)


if __name__=="__main__":unittest.main()
