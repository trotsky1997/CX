#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Inert module batch request and process guard units only."""
from pathlib import Path
import unittest

from s25_native_module_batch_observe import parse_request
from s25_native_module_batch_trace import batch_trace


class BatchObserver(unittest.TestCase):
    def test_exact_order_and_distinct_products(self):
        request=("cxc-native-module-batch/1\n"
                 "provider\tsample_alpha\t/task/alpha/provider.cppm\t/out/a.o\t/out/a.bmi\t/out/a.json\t/out/a.safety\n"
                 "provider\tsample_beta\t/task/beta/provider.cppm\t/out/b.o\t/out/b.bmi\t/out/b.json\t/out/b.safety\n"
                 "importer\t/task/app/main.cpp\t/out/i.o\t/out/i.json\tsample_alpha,sample_beta\n")
        rows=parse_request(request)
        self.assertEqual([row["kind"] for row in rows],["provider","provider","importer"])
        for bad in (request.replace("/out/b.o","/out/a.o"),request.replace("sample_beta\n","sample_alpha\n"),
                    "\n".join([request.splitlines()[0],request.splitlines()[3],*request.splitlines()[1:3]]),
                    request.replace("/task/alpha/provider.cppm","alpha/provider.cppm")):
            with self.assertRaises(AssertionError): parse_request(bad)

    def test_exact_native_batch_invocation(self):
        root=Path("/task");cx=Path("/tool/cx");cxc=Path("/sdk/bin/cxc")
        begin='1 execve("/tool/cx", ["/tool/cx", "--offline"], 0x0) = 0\n'
        batch=('2 execve("/sdk/bin/cxc", ["/sdk/bin/cxc", "-c", "--backend=native", '
               '"--compile-device=cpu", "--sysroot=/sdk/sysroot", "--module-batch=/task/batch.tsv", '
               '"--module-batch-facts=/task/batch.json"], 0x0) = 0')
        self.assertEqual(len(batch_trace(begin+batch,cx,cxc,root,True,False,False)["batches"]),1)
        for bad in (begin+batch+"\n"+batch,begin+batch.replace('"-c"','"-c", "--strict"'),
                    begin+batch+'\n3 execve("/usr/bin/gcc", ["gcc"], 0x0) = 0',
                    begin+batch+'\n3 connect(3, {sa_family=AF_INET}, 16) = -1'):
            with self.assertRaises(AssertionError):batch_trace(bad,cx,cxc,root,True,False,False)


if __name__=="__main__": unittest.main()
