#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Inert scheduling interval and ordering guards, not production output."""
from copy import deepcopy
import unittest

from s24_native_dag_observe import actual_success, actual_failure, overlap, schedule_observation, PRODUCT_NEEDS


def compile_event(package, start, end, result=0):
    return {"kind":"compile","package":package,"start":str(start),"end":str(end),
            "exit":result,"output":package+".o"}


class SchedulerObserver(unittest.TestCase):
    def test_actual_interval_guard(self):
        core=compile_event("core",1,2)
        left=compile_event("left",3,5)
        right=compile_event("right",4,6)
        app=compile_event("app",7,8)
        link={"kind":"link","start":"9","end":"10","exit":0,
              "inputs":["core.o","left.o","right.o","app.o"]}
        target={"kind":"target","start":"11","end":"12","exit":42}
        rows=[core,left,right,app,link,target]
        self.assertEqual(actual_success(rows,2,True),2)
        self.assertEqual(overlap([core,left,right,app]),2)
        for mutation in (
            lambda r:r[2].update(start="1"),
            lambda r:r[2].update(start="5"),
            lambda r:r[3].update(start="5"),
            lambda r:r[4].update(inputs=["left.o","left.o","right.o","app.o"]),
            lambda r:r[5].update(exit=0),
            lambda r:r[5].update(start="9"),
        ):
            bad=deepcopy(rows)
            mutation(bad)
            with self.assertRaises(AssertionError):
                actual_success(bad,2,True)
        with self.assertRaises(AssertionError):
            actual_success(rows,1,True)

    def test_schedule_report_ordering(self):
        rows=[]
        # Inert receipt with two concurrent sibling actions. No production
        # claim; mutations exercise only the report observation gate.
        for key,ready,start,finish,so,fo in (
            ("product/core",0,1,2,1,2),("product/left",2,3,5,3,5),
            ("product/right",2,4,6,4,6),("product/app",6,7,8,7,8),
            ("link/app",8,9,10,9,10)):
            rows.append({"id":key,"kind":"link" if key.startswith("link/") else "product",
                         "needs":sorted(PRODUCT_NEEDS[key]),"status":"succeeded",
                         "readyUs":ready,"startUs":start,"finishUs":finish,
                         "startOrdinal":so,"finishOrdinal":fo})
        report={"schema":"cx-native-package-schedule/1","status":"succeeded",
                "plannedActions":5,"dependencyEdges":5,"requestedJobs":2,"effectiveJobs":2,
                "workerLoops":2,"peakActive":2,"started":5,"succeeded":5,"failed":0,
                "skipped":0,"readyPushes":5,"readyPops":5,"elapsedUs":10,
                "failureObservedUs":None,"failureOrdinal":None,"runtimeFailed":False,"actions":rows}
        self.assertEqual(len(schedule_observation(report,2)),5)
        for mutation in (lambda r:r.update(peakActive=3),
                         lambda r:r["actions"][3].update(startOrdinal=5),
                         lambda r:r["actions"][4].update(status="skipped"),
                         lambda r:r["actions"].append(r["actions"][0])):
            bad=deepcopy(report);mutation(bad)
            with self.assertRaises(AssertionError): schedule_observation(bad,2)

    def test_failure_stops_successors(self):
        core=compile_event("core",1,2,1)
        self.assertEqual(actual_failure([core],"core"),[core])
        left=compile_event("left",3,5)
        with self.assertRaises(AssertionError):
            actual_failure([core,left],"core")
        with self.assertRaises(AssertionError):
            actual_failure([core,{"kind":"target"}],"core")


if __name__=="__main__": unittest.main()
