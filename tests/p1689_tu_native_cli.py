#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Observe new CXC native .ddi and .d outputs consumed by the actual CX TU parser."""
import argparse,json,subprocess,tempfile
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--cxc',type=Path,required=True);p.add_argument('--unit',type=Path,required=True);a=p.parse_args()
with tempfile.TemporaryDirectory() as d:
 root=Path(d); (root/'choice.h').write_text('#define WITH_PROVIDER 1\n')
 cases=[('api','module;\n#include "choice.h"\nexport module calc;\n#if WITH_PROVIDER\nexport import :part;\n#endif\n','calc',True,['calc:part']),
        ('part','export module calc:part;\n','calc:part',True,[]),('impl','module calc;\nint value();\n','',False,['calc'])]
 for label,source,module,inter,imports in cases:
    src=root/(label+'.cpp');src.write_text(source);obj=label+'.o'
    cmd=[a.cxc.resolve(),'--backend=native','-std=c++23','-E','-MD','-MF',label+'.d','-fdeps-format=p1689r5','-fdeps-file='+label+'.ddi','-fdeps-target='+obj,src,'-o',label+'.ii']
    subprocess.run(cmd,cwd=root,check=True,capture_output=True,timeout=30)
    raw=(root/(label+'.ddi')).read_bytes()
    out=subprocess.run([a.unit.resolve(),obj],input=raw,capture_output=True,check=True)
    assert json.loads(out.stdout)=={'module':module,'interface':inter,'imports':imports}
    assert src.name in (root/(label+'.d')).read_text()
    if label=='api':assert 'choice.h' in (root/(label+'.d')).read_text()
    assert subprocess.run([a.unit.resolve(),'wrong.o'],input=raw).returncode!=0
    print(label,json.loads(out.stdout))
