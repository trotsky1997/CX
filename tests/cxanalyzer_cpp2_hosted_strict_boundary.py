# SPDX-License-Identifier: Apache-2.0
"""Real installed Cpp2 translation and hosted Strict checks, not public editor acceptance."""
import argparse
import json
from pathlib import Path
import subprocess

p=argparse.ArgumentParser()
for key in ("compiler","cppfront","cppfront-include","directory"):
    p.add_argument("--"+key,type=Path,required=True)
# Optional runtime prefix for SDK executables which require a host namespace.
p.add_argument("--runner",type=Path)
args=p.parse_args()
root=args.directory.resolve();root.mkdir(parents=True,exist_ok=True)
cases=[("map","cxc_aggregate_cpp2_map_fixture.cpp2",None),
       ("mapped-int","cxc_mapped_type_conflict_public_fixture.cpp2","int"),
       ("mapped-long","cxc_mapped_type_conflict_public_fixture.cpp2","long")]
for name,fixture,ty in cases:
    directory=root/name;directory.mkdir(exist_ok=True)
    source=directory/"main.cpp2";source.write_bytes(Path(__file__).with_name(fixture).read_bytes())
    out=directory/"main.cpp"; log=[]
    def call(label,argv):
        run=subprocess.run([str(x) for x in argv],cwd=directory,capture_output=True,timeout=120)
        (directory/(label+".stdout")).write_bytes(run.stdout)
        (directory/(label+".stderr")).write_bytes(run.stderr)
        log.append(dict(phase=label,argv=[str(x) for x in argv],exit=run.returncode))
        (directory/"invocations.json").write_text(json.dumps(log,indent=2))
        return run
    translated=call("translate",([args.runner.resolve()] if args.runner else [])+
                    [args.cppfront.resolve(),source,"-output",out,"-cx-map"])
    assert translated.returncode==0,translated.stderr
    rows=[tuple(map(int,line.split())) for line in out.with_suffix(".cpp.cxmap").read_text().splitlines()]
    assert rows and all(len(row)==2 and min(row)>0 for row in rows)
    assert b"total" in out.read_bytes() and out.exists()
    # Match the production Cpp2 branch in src/build.cpp: the original
    # source directory is a quote root; the SDK's shipped headers are system headers.
    flags=["--strict","-std=c++23","-iquote",str(source.parent),
           "-isystem",str(args.cppfront_include.resolve())]
    if ty: flags+=["-DCX_TEST_MAPPED_TYPE="+ty]
    driver=args.compiler.resolve()
    checked=call("hosted-strict",[driver,"--backend=gcc",*flags,"-fsyntax-only",out])
    assert checked.returncode==0,checked.stderr
    for backend,reason in [("native",b"the strict C++ subset needs the CXC hosted C++ frontend"),
                           ("gcc",b"this compilation requires --backend=native")]:
        unsupported=call("editor-"+backend,[driver,"emit","editor-facts","--backend="+backend,*flags,out])
        assert unsupported.returncode!=0 and not unsupported.stdout.strip() and reason in unsupported.stderr,unsupported
    print(name,"real source map",len(rows),"rows; hosted Strict syntax passed; typed producer not available")
