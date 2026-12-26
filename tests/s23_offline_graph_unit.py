#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Pure graph observation/trace guards; no generated fake accepted execution."""
from copy import deepcopy
from pathlib import Path
import unittest

from s23_offline_graph_cli import offline_trace
from s23_offline_graph_observe import graph_observation, expected_edges, WORK


class GraphGate(unittest.TestCase):
    def test_selected_graph_and_topology_observer(self):
        # Inert shape only, never treated as actual CX output.
        nodes = ["core","left","right","host:tool","app"]
        edges = [{"from":a,"to":b,"alias":alias,"role":role,"constraint":constraint,"selectedVersion":version}
                 for a,b,alias,role,constraint,version in sorted(expected_edges(False))]
        actions = [{"id":"product/"+n,"package":n,"version":"1.3.0" if n=="core" else "0.1.0",
                    "role":"host" if n=="host:tool" else "target","target":"linux-x64","cpp":26,
                    "needs":["product/"+e["to"] for e in edges if e["from"]==n]} for n in nodes]
        graph = {"schema":"cx-package-action-graph/1","status":"resolved","request":"local",
                 "roots":["product/app"],"target":"linux-x64","actions":actions,
                 "order":[a["id"] for a in actions],
                 "edges":[{"from":"product/"+e["from"],"to":"product/"+e["to"],"role":e["role"]} for e in edges],
                 "work":{"selectedNodes":5,"dependencyEdges":5,"actionNodes":5,"actionEdges":5,"topologyChecks":5}}
        report = {"target":"linux-x64","roots":["app"],"request":"local","edges":edges,"packageActionGraph":graph,
                  "packages":{n:{"selectedVersion":"1.3.0" if n=="core" else "0.1.0",
                                  "path":"local/core" if n=="core" else n,
                                  "role":"host" if n=="host:tool" else "target"} for n in nodes},
                  "resolverWork":{**dict.fromkeys(WORK,0),"gatheredNodes":5,"visitedNodes":5,
                                  "gatherEdges":5,"dependencyEdges":5,"gatherReuses":1,"visitReuses":1,
                                  "constraintChecks":2,"solveCalls":1}}
        self.assertEqual(graph_observation(report)["graph"],graph)
        for mutate in (lambda r:r["edges"][0].update(selectedVersion="9.9.9"),
                       lambda r:r["packageActionGraph"]["work"].update(topologyChecks=0),
                       lambda r:r["packages"].update(unrelated={}),
                       lambda r:r["packageActionGraph"]["actions"][-1]["needs"].append("product/missing"),
                       lambda r:r["resolverWork"].update(candidateChecks=1)):
            bad=deepcopy(report)
            mutate(bad)
            with self.assertRaises(AssertionError):
                graph_observation(bad)

    def test_offline_process_and_connection_trace(self):
        root=Path("/task")
        cx=Path("/task/cx")
        row='123 execve("/task/cx", ["/task/cx", "project", "plan", "--offline"], 0x0) = 0'
        offline_trace(row,cx,root)
        for bad in (row.replace(", \"--offline\"",""), row+'\n124 connect(3, {sa_family=AF_INET}, 16) = -1',
                    row+'\n124 execve("/usr/bin/gcc", ["gcc"], 0x0) = 0'):
            with self.assertRaises(AssertionError):
                offline_trace(bad,cx,root)


if __name__=="__main__":unittest.main()
