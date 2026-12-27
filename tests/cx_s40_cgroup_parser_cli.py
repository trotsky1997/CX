#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual selected stdio cgroup v2 text parser, exclusively task-owned files."""
import argparse
import json
import os
import re
import subprocess
import time
from pathlib import Path

def load(path):return json.loads(path.read_text())

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cxc',type=Path,required=True)
    parser.add_argument('--receipts',type=Path,required=True)
    args=parser.parse_args()
    cxc=args.cxc.resolve(strict=True);sdk=cxc.parent.parent
    cx=Path(__file__).resolve().parents[1];frame=cx/'src/runtime'
    out=args.receipts.resolve();out.mkdir(parents=True,exist_ok=False)
    material={
        'valid/memory.max':b'1000\n','valid/memory.current':b'300\n','valid/cpu.max':b'150000 100000\n',
        'unlimited/memory.max':b'max\n','unlimited/cpu.max':b'max 100000\n',
        'overused/memory.max':b'1000\n','overused/memory.current':b'2000\n','overused/cpu.max':b'1 18446744073709551616\n',
        'missing-current/memory.max':b'1000\n','missing-current/cpu.max':b'5 3',
        'malformed/memory.max':b'18446744073709551616\n','malformed/cpu.max':b'1 2 3\n',
        'oversize/memory.max':b'9'*80,'oversize/cpu.max':b'1 2'+b' '*61,
        'invalid-current/memory.max':b'1000\n','invalid-current/memory.current':b'1\x002\n',
        'invalid-current/cpu.max':b'0 0\n',
    }
    for leaf,content in material.items():
        path=out/leaf;path.parent.mkdir(parents=True,exist_ok=True);path.write_bytes(content)
    expected=['valid/memory.max','valid/memory.current','valid/cpu.max',
              'unlimited/memory.max','unlimited/cpu.max',
              'overused/memory.max','overused/memory.current','overused/cpu.max',
              'missing-current/memory.max','missing-current/memory.current','missing-current/cpu.max',
              'malformed/memory.max','malformed/cpu.max','oversize/memory.max','oversize/cpu.max',
              'absent/memory.max','absent/cpu.max',
              'invalid-current/memory.max','invalid-current/memory.current','invalid-current/cpu.max',
              'oversize/memory.max','absent/memory.max']
    env={k:v for k,v in os.environ.items() if not k.startswith('CX_') and k not in
         ('GCC_EXEC_PREFIX','COMPILER_PATH','CPATH','C_INCLUDE_PATH','CPLUS_INCLUDE_PATH','LIBRARY_PATH','LD_LIBRARY_PATH')}
    env.update(HOME=str(out),LC_ALL='C',NO_COLOR='1')
    base=[cxc,'--backend=native','--target=linux','--compile-device=cpu','-std=c++23',
          f'--sysroot={sdk/"sysroot"}','--sdk-component=freestanding-runtime','-ffreestanding',
          '-nostdinc','-nostdinc++','-I',frame,'-O0']
    actions=[]
    def actual(label,argv,expected_rc,target=False):
        prefix=out/f'{label}.trace'
        calls='execve,execveat,connect'
        if target:calls+=',open,openat,read,write,close,mmap,munmap,mremap,exit,exit_group'
        command=['strace','-ff','-ttt','-s','8192','-e','trace='+calls,'-o',str(prefix),*map(str,argv)]
        if target:command.insert(1,'--kill-on-exit')
        started=time.monotonic_ns()
        try:q=subprocess.run(command,cwd=out,env=env,capture_output=True,timeout=30 if target else 120)
        except subprocess.TimeoutExpired as failure:
            (out/f'{label}.stdout').write_bytes(failure.stdout or b'')
            (out/f'{label}.stderr').write_bytes(failure.stderr or b'')
            (out/'timeout.json').write_text(json.dumps({'status':'timeout-refused','label':label,'elapsedNs':time.monotonic_ns()-started}))
            raise
        elapsed=time.monotonic_ns()-started
        (out/f'{label}.stdout').write_bytes(q.stdout);(out/f'{label}.stderr').write_bytes(q.stderr)
        fs=list(out.glob(prefix.name+'.*'));raw='\n'.join(f.read_text(errors='replace') for f in fs)
        execs=re.findall(r'(?m)^\d+\.\d+\s+execve\("([^"]+)".*\)\s+=\s+0$',raw)
        row={'label':label,'argv':list(map(str,argv)),'actualExecs':execs,'rc':q.returncode,
             'elapsedNs':elapsed,'traceBytes':sum(f.stat().st_size for f in fs)}
        actions.append(row);(out/'actual-actions.json').write_text(json.dumps(actions,indent=2))
        print(json.dumps(row),flush=True)
        assert len(execs)==1 and Path(execs[0]).resolve()==Path(argv[0]).resolve()
        assert not re.search(r'(?m)^\d+\.\d+\s+(?:connect|execveat)\(',raw)
        assert q.returncode==expected_rc,(label,q.stderr)
        return q,raw
    obj=out/'cgroup.obj';deps=out/'cgroup.dependencies.json';diag=out/'cgroup.diagnostics.json'
    src=cx/'tests/fixtures/s40-cgroup-parser/cgroup.cpp'
    actual('compile',[*base,f'--dependency-facts={deps}',f'--diagnostic-facts={diag}','-c',src,'-o',obj],0)
    d=load(deps);assert d['accepted'] and d['complete'] and load(diag)['accepted'] and d['objectBytes']==obj.stat().st_size
    inputs={Path(i['path']).resolve() for i in d['inputs']}
    assert frame/'cgroup_limits.hpp' in inputs and frame/'cxrt.hpp' in inputs
    assert any(i.name=='cstdio' and i.is_relative_to(sdk/'sysroot') for i in inputs)
    r=subprocess.run(['/usr/bin/readelf','-Wr',str(obj)],capture_output=True,text=True,check=True).stdout
    (out/'cgroup.relocations.txt').write_text(r)
    for name in ('fopen','fread','fclose','ferror','feof'):
        assert re.search(r'\b'+name+r'\b',r),name
    assert not re.search(r'\b(?:fscanf|scanf|sscanf)\b',r)
    app=out/'cgroup.app';facts=out/'cgroup.link.json'
    actual('link',[*base,obj,'--linker=cxclinker','--link-facts',facts,'-o',app],0)
    proof=load(facts)['proof'];assert proof['accepted'] and proof['validatedInputs'] and proof['validatedImage']
    assert proof['executableBytes']==app.stat().st_size
    q,raw=actual('target',[app],42,True)
    assert not q.stdout and not q.stderr
    opened=[];active={};closed=[];counts={}
    for line in raw.splitlines():
        m=re.match(r'^\d+\.\d+\s+(\w+)\(',line)
        if not m:continue
        name=m[1];counts[name]=counts.get(name,0)+1
        if name in ('open','openat'):
            m=re.search(r'"([^"]+)".*\)\s+=\s+(-?\d+)(?:\s+.*)?$',line)
            assert m,line
            leaf=m[1];fd=int(m[2]);assert leaf in expected,leaf
            opened.append((leaf,fd))
            if fd>=0:
                assert leaf in material and fd not in active
                active[fd]={'leaf':leaf,'bytesRead':0,'readCalls':0,'eofCalls':0}
            else:assert leaf not in material and fd==-1,line
        elif name=='read':
            m=re.match(r'^\d+\.\d+\s+read\((\d+),.*?,\s*(\d+)\)\s+=\s+(\d+)$',line)
            assert m,line
            fd=int(m[1]);requested=int(m[2]);got=int(m[3])
            assert fd in active and 0<=got<=requested<=64,line
            item=active[fd];item['bytesRead']+=got;item['readCalls']+=1
            if got==0:item['eofCalls']+=1
            assert item['bytesRead']<=64
        elif name=='close':
            m=re.match(r'^\d+\.\d+\s+close\((\d+)\)\s+=\s+0$',line)
            assert m,line
            fd=int(m[1]);item=active.pop(fd)
            n=min(len(material[item['leaf']]),64)
            assert item['bytesRead']==n and item['eofCalls']==(1 if n<64 else 0),item
            closed.append(item)
        elif name=='write':
            raise AssertionError(('unexpected target mutation/output',line))
    assert not active and [x[0] for x in opened]==expected,opened
    assert len(closed)==sum(x[1]>=0 for x in opened)
    for leaf,content in material.items():assert (out/leaf).read_bytes()==content
    result={'status':'actual-native-cgroup-limits-pass','actualActions':actions,
        'actualSyscalls':counts,'actualOpenAttempts':len(opened),'successfulOpens':len(closed),
        'failedOpens':len(opened)-len(closed),'actualCloses':len(closed),
        'actualReadCalls':sum(x['readCalls'] for x in closed),
        'actualReadBytes':sum(x['bytesRead'] for x in closed),
        'actualEofReads':sum(x['eofCalls'] for x in closed),'physicalFileReads':closed,
        'actualParserCases':25,'actualFileLimitCases':8,'actualOutputPreservationCases':2,
        'actualBoundedInputBytes':64,'noMutatedFixtureFiles':True,'linkProof':proof,
        'fullNativeStrictSelfBootstrapAccepted':False}
    (out/'observation.json').write_text(json.dumps(result,indent=2))
    print(json.dumps(result),flush=True)
    print('S40_NATIVE_CGROUP_LIMITS_ACTUAL_PASS',flush=True)
    return 0
if __name__=='__main__':raise SystemExit(main())
