#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual source declaration boundary; does not execute the pattern command."""
import argparse,json,re
from pathlib import Path
def main():
    ap=argparse.ArgumentParser()
    for n in ('root','before','observation'):ap.add_argument('--'+n,type=Path,required=True)
    a=ap.parse_args();root=a.root.resolve(strict=True);before=a.before.resolve(strict=True)
    main='src/main.cpp';full='src/pattern_consumers.hpp';narrow='src/pattern_cli.hpp'
    oldmain=(before/main).read_bytes();oldfull=(before/full).read_bytes()
    newmain=(root/main).read_bytes();newfull=(root/full).read_bytes();header=(root/narrow).read_bytes()
    oldinclude=b'#include "pattern_consumers.hpp"\n';decl=b'int pattern_command(const Options&);\n'
    assert oldmain.count(oldinclude)==1 and newmain==oldmain.replace(oldinclude,b'#include "pattern_cli.hpp"\n')
    assert newmain.count(b'cx::pattern_command(options)')==1
    assert oldfull.count(decl)==1 and newfull==oldfull.replace(b'#include "config_patterns.hpp"\n',
        b'#include "config_patterns.hpp"\n#include "pattern_cli.hpp"\n').replace(decl,b'')
    assert header.count(decl)==1 and b'struct Options;' in header and b'#include' not in header
    assert b'struct Options {' in (root/'src/cx.hpp').read_bytes()
    files=[p for p in (root/'src').rglob('*') if p.is_file() and p.suffix in ('.h','.hpp','.cpp','.cppm')]
    pattern=re.compile(rb'(?m)^\s*#\s*include\s*"pattern_consumers\.hpp"')
    owners=sorted(str(p.relative_to(root)) for p in files if pattern.search(p.read_bytes()))
    prior=json.loads((before/'owners.json').read_bytes())
    assert owners==[x for x in prior if x!=main] and len(owners)==17
    retained=['src/pattern_command.cpp','src/config_patterns.hpp','support/cx/regex.hpp',
              'support/cx/regex/regex_base.hpp','support/cx/core/text.hpp','support/cx/core/bounded.hpp']
    for rel in retained:assert (root/rel).read_bytes()==(before/rel).read_bytes(),rel
    assert b'int pattern_command(const Options& options) {' in (root/retained[0]).read_bytes()
    chain=[(full,b'#include "config_patterns.hpp"'),(retained[1],b'#include <cx/regex.hpp>'),
           (retained[2],b'#include <cx/regex/regex_base.hpp>'),(retained[3],b'#include <cx/core/text.hpp>'),
           (retained[4],b'#include "bounded.hpp"'),(retained[5],b'#include <ranges>')]
    for rel,line in chain:assert line in (root/rel).read_bytes(),rel
    result={'scope':'cp41-pattern-cli-source-boundary','sourceFilesScanned':len(files),
        'callSites':1,'completeOwners':owners,'formerCausalChain':len(chain),
        'retainedExactSourcePaths':retained,'actualMainCallAndDefinitionUnchanged':True,
        'oldBytes':{main:len(oldmain),full:len(oldfull)},
        'newBytes':{main:len(newmain),full:len(newfull),narrow:len(header)},
        'compilerInvocations':0,'linkInvocations':0,'targetInvocations':0}
    a.observation.parent.mkdir(parents=True,exist_ok=True)
    a.observation.write_text(json.dumps(result,indent=2)+'\n')
    print('Actual pattern CLI declaration boundary PASS; no compiler or target')
if __name__=='__main__':main()
