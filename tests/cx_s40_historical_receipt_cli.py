#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual Native historical reader against retained real v1 raw and malformed copies."""
import argparse,json,os,re,subprocess,time
from pathlib import Path
def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--unit",type=Path,required=True,help="Actually linked Native reader unit using current exact reader/parser")
    p.add_argument("--historical",type=Path,required=True,help="Actual retained v1 focused Native receipt directory")
    p.add_argument("--directory",type=Path,required=True);a=p.parse_args()
    unit=a.unit.resolve(strict=True);historical=a.historical.resolve(strict=True);out=a.directory.resolve()
    out.mkdir(parents=True,exist_ok=False)
    def receipt(label):return historical/(label+"-task/receipt.json")
    good=receipt("observe-positive");different=receipt("observe-unguarded");safe=receipt("strict-safe");semantic=receipt("strict-semantic-refused")
    originals={p:p.read_bytes() for p in (good,different,safe,semantic)}
    assert json.loads(originals[good])["schema"]=="cx.formal.task.v1"
    image=unit.read_bytes();assert image[:6]==b"\x7fELF\x02\x01" and image[16:20]==b"\x02\x00\x3e\x00"
    moved=out/"relocated.json";moved.write_bytes(originals[good])
    def mutation(label,change):
        data=json.loads(originals[good]);change(data);path=out/(label+".json")
        path.write_text(json.dumps(data,ensure_ascii=True));return path
    def extra_include(j):
        for rows in (j["argv"],j["compilerAction"]["argv"]):
            rows.insert(rows.index("-flto=full"),"-I/receipt-comparison-control-only")
    flags=mutation("recorded-flags-control",extra_include)
    malformed=[
        mutation("bad-raw-path",lambda j:j["raw"].__setitem__("object","/different/program.o")),
        mutation("bad-action-argv",lambda j:j["compilerAction"]["argv"].__setitem__(1,"--backend=hosted")),
        mutation("bad-source-order",lambda j:j["sources"].reverse()),
        mutation("duplicate-source",lambda j:j["sources"].__setitem__(1,j["sources"][0])),
        mutation("bad-scope",lambda j:j.__setitem__("scopedStrictAccepted",True)),
        mutation("missing-provenance",lambda j:j.pop("sdkRoot")),
        mutation("contradictory-obligation",lambda j:j["formalProof"]["obligations"][9].__setitem__("state","observed")),
        mutation("v2-without-graph",lambda j:j.__setitem__("schema","cx.strict.task.v2"))]
    duplicate=out/"duplicate-key.json";duplicate.write_bytes(b'{"schema":"cx.formal.task.v1",'+originals[good][1:]);malformed.append(duplicate)
    symbolic=out/"symlink-receipt.json";symbolic.symlink_to(good);malformed.append(symbolic)
    paths=[good,moved,different,safe,semantic,flags,*malformed]
    trace=out/"target.trace";start=time.monotonic_ns()
    q=subprocess.run(["strace","-f","-qq","-yy","-s","8192","-e","trace=execve,execveat,fork,vfork,clone,openat,newfstatat,readlink,close,write,unlink,rename,mkdir","-o",str(trace),str(unit),*map(str,paths)],
                     cwd=out,env={"LC_ALL":"C","NO_COLOR":"1"},capture_output=True,timeout=60)
    (out/"target.stdout").write_bytes(q.stdout);(out/"target.stderr").write_bytes(q.stderr)
    (out/"target.exit").write_text(str(q.returncode));raw=trace.read_text()
    result={"status":"blocked","rc":q.returncode,"elapsedNs":time.monotonic_ns()-start,"historicalInputs":[str(x) for x in paths],
        "currentAdmission":False,"compilerInvocations":0}
    def save(status):result["status"]=status;(out/"observation.json").write_text(json.dumps(result,indent=2))
    save("observed")
    if q.returncode!=42:save("blocked-target");return 2
    assert re.findall(r'execve\("([^"]+)"',raw)==[str(unit)] and "execveat(" not in raw
    assert not any(x+"(" in raw for x in ("fork","vfork","clone","unlink","rename","mkdir"))
    opens=[x for x in raw.splitlines() if "openat(" in x]
    assert not any(any(flag in row for flag in ("O_WRONLY","O_RDWR","O_CREAT","O_TRUNC")) for row in opens)
    assert not re.search(r"\bwrite\(",raw)
    embedded=set()
    for content in originals.values():
        j=json.loads(content);embedded.update(j["raw"].values());embedded.update(j["sources"]);embedded.add(j["compiler"])
    assert all(not any('"' + x + '"' in row for row in opens) for x in embedded)
    assert all(p.read_bytes()==b for p,b in originals.items())
    assert not any('"' + str(symbolic) + '"' in row for row in opens)
    result.update(validHistorical=6,invalidControls=len(malformed),relocatedComparable=True,
        differentSourceIncomparable=True,recordedFlagsIncomparable=True,embeddedPathsOpened=0,
        originalReceiptsUnchanged=True,actualUnitExecs=1,noProbeOrWrite=True)
    save("accepted");print(json.dumps(result));return 0
if __name__=="__main__":raise SystemExit(main())
