#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Pure CPS model-work, input extent and no-execution observation guards."""
from pathlib import Path
import unittest

from s28_cps_model_observe import json_extent,model_work,model_trace,WORK


class ModelObserver(unittest.TestCase):
    def test_actual_structure_count(self):
        # Count values, not object keys; only containers contribute depth.
        self.assertEqual(json_extent({"a":[1,{"b":None}],"c":"text"}),(6,3))
        good=dict.fromkeys(WORK,0)
        self.assertEqual(model_work(good),good)
        for field,value in (("jsonNodes",True),("dependencyEdges",-1),("descriptorBytes","4")):
            with self.assertRaises(AssertionError):model_work({**good,field:value})

    def test_only_actual_local_cx_process_and_metadata_reads(self):
        root=Path("/task")
        cx=Path("/tool/cx")
        prefix='1 execve("/tool/cx", ["/tool/cx", "interop", "cps", "inspect"], 0x0) = 0\n'
        valid=prefix+'1 openat(AT_FDCWD, "/task/Widget.cps", O_RDONLY) = 3</task/Widget.cps>'
        self.assertEqual(model_trace(valid,cx,root),["/task/Widget.cps"])
        for bad in (valid+'\n1 openat(AT_FDCWD, "/task/lib/libwidget.a", O_RDONLY) = 4</task/lib/libwidget.a>',
                    valid+'\n2 execve("/usr/bin/gcc", ["gcc"], 0x0) = 0',
                    valid+'\n2 connect(3, {sa_family=AF_INET}, 16) = -1'):
            with self.assertRaises(AssertionError):model_trace(bad,cx,root)


if __name__=="__main__":unittest.main()
