#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exact source ownership cut, not a semantic-cache runtime test."""
import argparse,json,re
from pathlib import Path
def main():
    ap=argparse.ArgumentParser()
    for name in ('root','before','observation'):
        ap.add_argument('--'+name,type=Path,required=True)
    a=ap.parse_args();root=a.root.resolve(strict=True);before=a.before.resolve(strict=True)
    main='src/main.cpp';protocol='src/editor_protocol.hpp';header='src/editor_cli.hpp'
    oldmain=(before/main).read_bytes();oldprotocol=(before/protocol).read_bytes()
    newmain=(root/main).read_bytes();newprotocol=(root/protocol).read_bytes();newheader=(root/header).read_bytes()
    remove=b'#include "editor_protocol.hpp"\n#include "editor_cxtsp.hpp"\n'
    assert oldmain.count(remove)==1 and newmain==oldmain.replace(remove,b'#include "editor_cli.hpp"\n')
    assert newmain.count(b'cx::editor::command(options)')==2 and newmain.count(b'cx::editor::cxlsp(options)')==1
    assert oldprotocol.count(b'int cxlsp(const Options&);\n')==1 and oldprotocol.count(b'int command(const Options&);\n')==1
    assert newprotocol==oldprotocol.replace(b'#include "cx.hpp"\n',b'#include "cx.hpp"\n#include "editor_cli.hpp"\n').replace(
        b'int cxlsp(const Options&);\n',b'').replace(b'int command(const Options&);\n',b'')
    assert b'int cxlsp(const Options&, LspTools);' in newprotocol
    assert newheader.count(b'int command(const Options&);')==1 and newheader.count(b'int cxlsp(const Options&);')==1
    assert b'struct Options;' in newheader and b'#include' not in newheader
    assert b'struct Options {' in (root/'src/cx.hpp').read_bytes()
    expected=json.loads((before/'owners.json').read_bytes())
    owners={}
    src=[p for p in (root/'src').rglob('*') if p.suffix in ('.h','.hpp','.cpp','.cppm') and p.is_file()]
    for name,prior in expected.items():
        pattern=re.compile(rb'(?m)^\s*#\s*include\s*"'+name.encode()+rb'"')
        observed=sorted(str(p.relative_to(root)) for p in src if pattern.search(p.read_bytes()))
        assert observed==[x for x in prior if x!=main],(name,observed)
        owners[name]=observed
    retained=['src/editor_semantic_delta.hpp','src/editor_semantic_delta.cpp','src/editor_cxtsp.hpp',
              'src/editor_command.cpp','src/editor_cxlsp.cpp']
    for name in retained:assert (root/name).read_bytes()==(before/name).read_bytes(),name
    assert b'int command(const Options& options) {' in (root/'src/editor_command.cpp').read_bytes()
    assert b'int cxlsp(const Options& options) { return cxlsp(options, native_tools()); }' in (root/'src/editor_cxlsp.cpp').read_bytes()
    result={'scope':'cp39-editor-cli-source-boundary','sourceFilesScanned':len(src),
        'callSites':{'command':2,'cxlsp':1},'directCompleteOwners':owners,
        'retainedExactSourcePaths':retained,'mainCallsAndDefinitionsUnchanged':True,
        'oldBytes':{main:len(oldmain),protocol:len(oldprotocol)},
        'newBytes':{main:len(newmain),protocol:len(newprotocol),header:len(newheader)},
        'compilerInvocations':0,'linkInvocations':0,'targetInvocations':0}
    a.observation.parent.mkdir(parents=True,exist_ok=True)
    a.observation.write_text(json.dumps(result,indent=2)+'\n')
    print('Actual editor CLI declaration boundary PASS; no compiler or target')
if __name__=='__main__':main()
