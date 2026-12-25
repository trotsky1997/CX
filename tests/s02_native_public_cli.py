#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Compile actual public S02 collection headers in two native TUs, link and execute on Linux."""
from pathlib import Path
import argparse,json,re,shutil,subprocess,sys
ap=argparse.ArgumentParser(description=__doc__)
for n in ('cxc','include','work'): ap.add_argument('--'+n,required=True,type=Path)
ap.add_argument("--link-mode", choices=("internal","system-cxx-abi"), default="internal",help="Explicit link policy, never a fallback; system mode only passes the native objects to cc.")
a=ap.parse_args(); cxc=a.cxc.resolve(strict=True); inc=a.include.resolve(strict=True)
w=a.work.resolve();w.mkdir(parents=True,exist_ok=True)
src=Path(__file__).resolve().parent/'s02_native_public'; trace=shutil.which('strace')
if not trace: raise SystemExit('this native provenance test needs strace')
def run(step,cmd):
    log=w/(step+'.execve')
    r=subprocess.run([trace,'-f','-qq','-s','512','-e','trace=execve','-o',str(log),*map(str,cmd)],cwd=w,text=True,capture_output=True,timeout=120)
    (w/(step+'.stderr')).write_text(r.stderr);(w/(step+'.stdout')).write_text(r.stdout)
    bins=re.findall(r'execve\("([^"]+)"',log.read_text())
    fallback=[x for x in bins if re.fullmatch(r'(?:[\w.-]+-)?(?:cc1plus|cc1|clang(?:\+\+)?|g\+\+|gcc)(?:-[0-9.]+)?',Path(x).name)]
    if fallback: raise SystemExit(f'{step}: external compiler fallback: {fallback}')
    if r.returncode: raise SystemExit(f'{step} exited {r.returncode}: {r.stderr[:1500]}')
    return r.stdout
args=[cxc,'--backend=native','-std=c++23','-I'+str(inc)]
for stem in ('library','main'):
    run(stem,[*args,'-c',src/(stem+'.cpp'),'-o',w/(stem+'.o')])
    d=(w/(stem+'.o')).read_bytes()[:20]
    if d[:4]!=b'\x7fELF' or int.from_bytes(d[16:18],'little')!=1:raise SystemExit(stem+': not a relocatable ELF.')
if a.link_mode=="internal":
    run('link',[*args,'--linker=cxclinker',w/'main.o',w/'library.o','-o',w/'client'])
else:
    cc=shutil.which("cc")
    if not cc:raise SystemExit("cc driver not installed for explicit system C++ ABI mode")
    # The system driver receives only existing ELF objects; no user source.
    run('system-link',[cc,w/'main.o',w/'library.o','-lstdc++','-lgcc_s','-o',w/'client'])
h=(w/'client').read_bytes()[:20]
if h[:4]!=b'\x7fELF' or int.from_bytes(h[16:18],'little') not in (2,3):raise SystemExit('Linux executable was not generated')
run('execute',[w/'client']);print(f'PASS: public StaticVec/Ring users, two Native ELF objects, link={a.link_mode}, exit 0 (31+11).')
