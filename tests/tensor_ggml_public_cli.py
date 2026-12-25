#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Run the actual installed/worktree CX CLI, built with its optional ggml component."""
import argparse
import json
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cx',type=Path,required=True)
    cx=str(parser.parse_args().cx.resolve())
    with TemporaryDirectory() as work:
        path=Path(work)/'ggml input.json'
        def run(op, document, success=True):
            path.write_text(json.dumps(document),encoding='utf-8')
            proc=subprocess.run([cx,'tool','tensor',op,'--from',str(path),'--backend','ggml','--json'],
                                cwd=work,capture_output=True,text=True,timeout=30)
            if not success:
                assert proc.returncode!=0,(proc.stdout,proc.stderr)
                assert 'ggml' in (proc.stdout+proc.stderr).lower(),(proc.stdout,proc.stderr)
                return
            assert proc.returncode==0,(proc.stdout,proc.stderr)
            data=json.loads(proc.stdout)
            assert data['format']=='cx-tensor-result/1' and data['backend']=='ggml',data
            return data
        matrix=run('matmul',{'a':[[1,2,3],[4,5,6]],'b':[[7,8],[9,10],[11,12]]})
        assert matrix['shape']==[2,2] and matrix['values']==[[58,64],[139,154]],matrix
        document={'nodes':[{'id':'x','op':'input','shape':[2,2],'values':[1,-2,3,4]},
                           {'id':'y','op':'constant','shape':[2,2],'values':[2,0,0,3]},
                           {'id':'p','op':'matmul','inputs':['x','y']},
                           {'id':'r','op':'relu','inputs':['p']},
                           {'id':'s','op':'sum','inputs':['r']}],'outputs':['p','r','s','p']}
        out=run('graph',document)['outputs']
        assert [(v['shape'],v['values']) for v in out]==[([2,2],[2,-6,6,12]),([2,2],[2,0,6,12]),([],[20]),([2,2],[2,-6,6,12])],out
        document['nodes'].append({'id':'axis','op':'softmax','axis':0,'inputs':['x']})
        document['outputs']=['axis'];run('graph',document,False)
        print('public ggml: rectangular matmul; graph 4 outputs; unsupported-axis rejected')
if __name__=='__main__':main()
