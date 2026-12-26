#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual source dependency ownership cut; no compiler/product execution."""
import argparse,json,re
from pathlib import Path
def main():
    p=argparse.ArgumentParser()
    for name in ('root','before','observation'):
        p.add_argument('--'+name,type=Path,required=True)
    a=p.parse_args();root=a.root.resolve(strict=True);before=a.before.resolve(strict=True)
    paths=['src/main.cpp','src/native_api_service.hpp','src/native_api.hpp']
    old={x:(before/x).read_bytes() for x in paths}
    new={x:(root/x).read_bytes() for x in paths}
    service=b'#include "native_api_service.hpp"\n'
    api=b'#include "native_api.hpp"\n'
    declaration=b'int api_service_command(const Options&);\n'
    assert old[paths[0]].count(service)==1 and old[paths[0]].count(api)==1
    assert new[paths[0]]==old[paths[0]].replace(service,b'')
    assert new[paths[0]].count(b'cx::api_service_command(options)')==1
    assert old[paths[1]].count(declaration)==1 and new[paths[1]]==old[paths[1]].replace(declaration,b'')
    assert b'int api_service_command(const Options&,const ApiServiceDispatch&);' in new[paths[1]]
    assert new[paths[2]]==old[paths[2]].replace(b'} // namespace cx\n',
        b'// CLI dispatch declaration; the owning service/worker implementation is private to its consumers.\n'+
        declaration+b'} // namespace cx\n')
    # Observe actual remaining direct complete-type owners and exact
    # former causal chain; no claim all indirect includes are gone.
    owners=sorted(str(x.relative_to(root)) for x in (root/'src').glob('*.cpp') if service in x.read_bytes())
    assert owners==['src/msvc_command.cpp','src/native_api.cpp','src/native_api_service.cpp','src/runner.cpp'],owners
    impl=(root/'src/native_api_service.cpp').read_bytes()
    assert b'int api_service_command(const Options& options){' in impl
    assert b'return api_service_command(options,[](const Options& selected){return dispatch(selected);});' in impl
    chain=[
        ('src/native_api_service.hpp',b'#include "native_api_worker_inputs.hpp"'),
        ('src/native_api_worker_inputs.hpp',b'#include <cx/api/worker_plan.hpp>'),
        ('support/cx/api/worker_plan.hpp',b'#include <cx/api/runner.hpp>'),
        ('support/cx/api/runner.hpp',b'#include <cx/api/app.hpp>'),
        ('support/cx/api/app.hpp',b'#include <cx/http/problem.hpp>'),
        ('support/cx/http/problem.hpp',b'#include "cx/core/prelude.hpp"'),
        ('support/cx/core/prelude.hpp',b'#include "bounded.hpp"'),
        ('support/cx/core/bounded.hpp',b'#include <ranges>')]
    for rel,line in chain:assert line in (root/rel).read_bytes(),rel
    result={'scope':'cp38-api-command-declaration-source-boundary',
            'changedSourcePaths':paths,'formerCausalChain':len(chain),'completeHeaderDirectOwners':owners,
            'mainCallUnchanged':True,'mainDirectCompleteHeaderRemoved':True,
            'actualDefinitionRetained':True,'boundedRangesUnchangedByScope':True,
            'beforeBytes':{x:len(y) for x,y in old.items()},'afterBytes':{x:len(y) for x,y in new.items()},
            'compilerInvocations':0,'linkInvocations':0,'targetInvocations':0}
    a.observation.parent.mkdir(parents=True,exist_ok=True)
    a.observation.write_text(json.dumps(result,indent=2)+'\n')
    print('Actual API command declaration source boundary PASS; no compiler or target')
if __name__=='__main__':main()
