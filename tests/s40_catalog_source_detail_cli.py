#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Three actual canonical offline source detail controls, using a retained local mirror."""
import argparse,json,os,re,subprocess,time
from pathlib import Path
def main():
    ap=argparse.ArgumentParser()
    for name in ('cx','mirror','project','directory'):
        ap.add_argument('--'+name,type=Path,required=True)
    a=ap.parse_args()
    cx=a.cx.resolve(strict=True)
    mirror=a.mirror.resolve(strict=True)
    project=a.project.resolve(strict=True)
    out=a.directory.resolve()
    out.mkdir(parents=True,exist_ok=False)
    env={k:v for k,v in os.environ.items() if not k.startswith('CX_')}
    env.update(NO_COLOR='1',LC_ALL='C',HTTPS_PROXY='http://127.0.0.1:1',https_proxy='http://127.0.0.1:1',
               ALL_PROXY='http://127.0.0.1:1',all_proxy='http://127.0.0.1:1',NO_PROXY='',no_proxy='')
    observations=[]
    for provider,expected in (('vcpkg','1.2.3#2'),('bcr','1.2.3'),('xmake','v1.2.3')):
        argv=[str(cx),'pkg','info',provider+':libabc@1.2.3','--index-dir',str(mirror),
              '--offline','--target','windows-x64-gnu','--json']
        trace=out/(provider+'.trace')
        before=time.monotonic_ns()
        result=subprocess.run(['strace','-f','-s','4096','-e','trace=execve,connect','-o',str(trace),*argv],
                              cwd=project,env=env,capture_output=True,timeout=30)
        elapsed=time.monotonic_ns()-before
        (out/(provider+'.stdout')).write_bytes(result.stdout)
        (out/(provider+'.stderr')).write_bytes(result.stderr)
        raw=trace.read_text()
        row={'provider':provider,'argv':argv,'rc':result.returncode,'elapsedNs':elapsed,
             'connectCalls':len(re.findall(r'\bconnect\(',raw))}
        observations.append(row)
        (out/'observations.json').write_text(json.dumps(observations,indent=2))
        assert result.returncode==0,row
        assert not row['connectCalls'],row
        data=json.loads(result.stdout)
        package=data['package']
        assert data['registry']==provider and data['name']=='libabc'
        assert data['version']==expected and data['requested_version']==expected
        assert package['format']=='cx-package/1' and package['provider']==provider and package['registry']==provider
        assert package['name']=='libabc' and package['version']==expected
        assert package['locator']==provider+':libabc@'+expected and package['provenance']['transport']=='snapshot'
        if provider=='vcpkg':
            assert data['revision']['port-version']==2 and data['latest_version']==expected
        elif provider=='bcr':
            assert data['source']['strip_prefix']=='libabc' and data['source']['url']=='https://example.invalid/libabc-1.2.3.zip'
        else:
            assert data['versions']==[expected] and data['latest_version']==expected
        row.update(version=expected,stdoutBytes=len(result.stdout),sourceDetail=True)
        (out/'observations.json').write_text(json.dumps(observations,indent=2))
    print('Actual canonical local catalog source detail PASS: 3 providers, zero connect')
if __name__=='__main__':
    main()
