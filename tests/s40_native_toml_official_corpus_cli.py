#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Pinned official TOML1.0 corpus against an actual Native typed decoder."""
import argparse,json,math,re,struct,subprocess,tarfile,time
from pathlib import Path,PurePosixPath

COMMIT="ce08da1ddb075d1c7596d663c7fcba9a2ae02c5c"
VERSION="v2.2.0"
URL="https://codeload.github.com/toml-lang/toml-test/tar.gz/"+COMMIT
LIST="tests/files-toml-1.0.0"
TAGS={"string","integer","float","bool","datetime","datetime-local","date-local","time-local"}

def identity(p):
    s=p.stat()
    return {"path":str(p),"device":s.st_dev,"inode":s.st_ino,"bytes":s.st_size,"mtimeNs":s.st_mtime_ns}

def unique(pairs):
    out={}
    for key,value in pairs:
        if key in out:raise ValueError("duplicate JSON key: "+repr(key))
        out[key]=value
    return out

def no_constant(value):raise ValueError("non-JSON constant "+value)
def read_json(data):
    return json.loads(data.decode("utf-8"),object_pairs_hook=unique,parse_constant=no_constant)

def leaf(node):
    return isinstance(node,dict) and set(node)=={"type","value"} and isinstance(node["type"],str) and isinstance(node["value"],str)

def project(node):
    # The Native decoder emits each actual floating value's binary64 bits,
    # not the input spelling. Only this test adapter converts those bits.
    if leaf(node):
        kind,value=node["type"],node["value"]
        if kind=="float-bits":
            if not re.fullmatch("[0-9a-f]{16}",value):raise ValueError("invalid actual float bits")
            number=struct.unpack(">d",bytes.fromhex(value))[0]
            return {"type":"float","value":repr(number)}
        if kind not in TAGS or kind=="float":raise ValueError("invalid actual native tag "+kind)
        if kind=="integer":
            if not re.fullmatch(r"0|-?[1-9][0-9]*",value) or not -(1<<63)<=int(value)<1<<63:
                raise ValueError("invalid actual int64 decimal")
        if kind=="bool" and value not in ("true","false"):raise ValueError("invalid actual bool")
        return {"type":kind,"value":value}
    if isinstance(node,dict):return {key:project(value) for key,value in node.items()}
    if isinstance(node,list):return [project(value) for value in node]
    raise ValueError("invalid actual typed node")

def date_days(y,m,d):
    # Proleptic Gregorian, including year 0. Match nanosecond comparison
    # used by the official v2.2.0 Go comparator, not Python microseconds.
    if not 1<=m<=12:raise ValueError("month")
    leap=y%4==0 and (y%100!=0 or y%400==0)
    months=[31,29 if leap else 28,31,30,31,30,31,31,30,31,30,31]
    if not 1<=d<=months[m-1]:raise ValueError("day")
    p=y-1
    return 365*p+p//4-p//100+p//400+sum(months[:m-1])+d-1

def date_value(kind,value):
    value=value.replace(" ","T").replace("t","T").replace("z","Z")
    date=r"([0-9]{4})-([0-9]{2})-([0-9]{2})"
    clock=r"([0-9]{2}):([0-9]{2}):([0-9]{2})(?:\.([0-9]+))?"
    if kind=="date-local":
        m=re.fullmatch(date,value)
        if not m:raise ValueError("date format")
        return date_days(*map(int,m.groups()))
    if kind=="time-local":
        m=re.fullmatch(clock,value);days=0
    elif kind=="datetime-local":
        m=re.fullmatch(date+"T"+clock,value)
    else:
        m=re.fullmatch(date+"T"+clock+r"(Z|[+-][0-9]{2}:[0-9]{2})",value)
    if not m:raise ValueError("date/time format")
    g=m.groups()
    if kind!="time-local":days=date_days(*map(int,g[:3]));g=g[3:]
    h,minute,sec=map(int,g[:3]);fraction=g[3] or ""
    if h>23 or minute>59 or sec>59:raise ValueError("clock range")
    nanos=int((fraction+"000000000")[:9])
    seconds=days*86400+h*3600+minute*60+sec
    if kind=="datetime" and g[4]!="Z":
        zone=g[4];zh,zm=int(zone[1:3]),int(zone[4:6])
        if zh>23 or zm>59:raise ValueError("offset range")
        seconds-=(1 if zone[0]=="+" else -1)*(zh*3600+zm*60)
    return seconds,nanos

def compare(want,have,path=()):
    """Return first actual type/value mismatch, matching official semantics."""
    def bad(reason):return {"path":list(path),"reason":reason,"expected":want,"actual":have}
    if leaf(want):
        if not leaf(have) or want["type"]!=have["type"]:return bad("type")
        kind=want["type"];a,b=want["value"],have["value"]
        if kind not in TAGS:raise ValueError("unknown official tag "+kind)
        if kind=="float":
            x,y=float(a),float(b)
            same=x==y or (math.isnan(x) and math.isnan(y))
        elif kind.startswith(("datetime","date-local","time-local")):
            same=date_value(kind,a)==date_value(kind,b)
        elif kind=="bool":same=a.lower()==b.lower()
        else:same=a==b
        return None if same else bad("typed value")
    if isinstance(want,dict):
        if not isinstance(have,dict) or leaf(have):return bad("table type")
        if set(want)!=set(have):return bad("table keys")
        for key in sorted(want):
            mismatch=compare(want[key],have[key],path+(key,))
            if mismatch:return mismatch
        return None
    if isinstance(want,list):
        if not isinstance(have,list) or len(want)!=len(have):return bad("array length/type")
        for i,(a,b) in enumerate(zip(want,have)):
            mismatch=compare(a,b,path+(i,))
            if mismatch:return mismatch
        return None
    raise ValueError("invalid official expected node")

def failure_diagnostic(raw,rc,input_bytes):
    d=read_json(raw)
    keys={"schema","status","code","byte","line","column","scalar","lexical","hasRelated","relatedByte","relatedLine","relatedColumn"}
    if not isinstance(d,dict) or set(d)!=keys or d["schema"]!="cx.native-toml-decode-error.v1":
        raise ValueError("invalid actual decoder refusal schema")
    if d["status"]!={2:"invalid",3:"unsupported",4:"resource",5:"transport"}[rc]:
        raise ValueError("actual refusal status/rc mismatch")
    for name in keys-{"schema","status","hasRelated"}:
        if type(d[name]) is not int or d[name]<0:raise ValueError("invalid refusal field "+name)
    if type(d["hasRelated"]) is not bool or d["byte"]>input_bytes or not d["line"] or not d["column"]:
        raise ValueError("invalid actual source point")
    if d["hasRelated"] and (d["relatedByte"]>input_bytes or not d["relatedLine"] or not d["relatedColumn"]):
        raise ValueError("invalid actual related point")
    if rc==2 and d["code"] not in {1,2,3,4,5,6,7,8,9,12,13}:
        raise ValueError("invalid refusal without actual invalid-parser error")
    if rc==3 and (d["code"]!=10 or d["scalar"]!=2):
        raise ValueError("unsupported refusal missing actual scalar classification")
    return d

def classify(valid,rc,stdout,stderr,expected,input_bytes):
    row={}
    if rc==0:
        if not valid:return {"outcome":"invalid-accepted"}
        try:
            raw=read_json(stdout)
            if not isinstance(raw,dict) or leaf(raw):raise ValueError("root must be typed table")
            have=project(raw)
            if stderr:raise ValueError("unexpected success stderr")
            mismatch=compare(expected,have)
            row={"outcome":"value-mismatch" if mismatch else "valid-pass","projection":have}
            if mismatch:row["mismatch"]=mismatch
            return row
        except (ValueError,TypeError,OverflowError,UnicodeError) as exc:
            return {"outcome":"decoder-protocol-failure","detail":str(exc)}
    if rc in (2,3,4,5):
        try:
            d=failure_diagnostic(stderr,rc,input_bytes)
            if stdout and rc!=5:raise ValueError("unexpected refusal stdout")
        except (ValueError,TypeError,OverflowError,UnicodeError) as exc:
            return {"outcome":"decoder-protocol-failure","detail":str(exc)}
        outcome={2:"valid-refused" if valid else "invalid-pass",3:"unsupported",4:"resource-limit",5:"transport-failure"}[rc]
        return {"outcome":outcome,"diagnostic":d}
    return {"outcome":"decoder-execution-failure"}

def open_corpus(archive):
    # Only read immutable official fixture data. Never extract or execute
    # any archive member. Require the full version-specific list.
    prefix="toml-test-"+COMMIT+"/"
    with tarfile.open(archive,"r:gz") as tar:
        members={}
        for m in tar.getmembers():
            if not m.name.startswith(prefix):continue
            rel=m.name[len(prefix):]
            if rel in members:raise ValueError("duplicate archive member "+rel)
            members[rel]=m
        def read(name):
            path=PurePosixPath(name)
            if path.is_absolute() or ".." in path.parts or name not in members:
                raise ValueError("missing or invalid pinned member "+name)
            m=members[name]
            if not m.isfile() or m.size>32*1024*1024:raise ValueError("not bounded data member "+name)
            return tar.extractfile(m).read()
        listing=read(LIST)
        paths=listing.decode("ascii").splitlines()
        if len(paths)!=len(set(paths)) or not paths:raise ValueError("invalid official list")
        cases=[];expected_names=set()
        for name in paths:
            pp=PurePosixPath(name)
            if pp.is_absolute() or ".." in pp.parts or pp.parts[0] not in ("valid","invalid"):
                raise ValueError("invalid official test path "+name)
            if pp.suffix==".json":
                if pp.parts[0]!="valid":raise ValueError("unexpected expected case "+name)
                expected_names.add(name)
                continue
            if pp.suffix!=".toml":raise ValueError("unexpected official list member "+name)
            valid=pp.parts[0]=="valid"
            document=read("tests/"+name)
            expected_name=str(pp.with_suffix(".json")) if valid else None
            expected=read("tests/"+expected_name) if valid else None
            # Preflight expected data before invoking any decoder case.
            if valid:
                tree=read_json(expected)
                if not isinstance(tree,dict) or leaf(tree) or compare(tree,tree):
                    raise ValueError("invalid official expected root "+name)
            cases.append((name,valid,document,expected_name,expected))
        if expected_names!={x[3] for x in cases if x[1]}:raise ValueError("official valid pairing mismatch")
        return listing,read("LICENSE"),cases

def verify_decoder(binary,ledger_path):
    ledger=read_json(ledger_path.read_bytes());row=ledger["actions"]["link"]
    if row["status"]!="observed" or row["rc"]!=0:raise ValueError("actual link not observed")
    if "--linker=cxclinker" not in row["argv"]:raise ValueError("not actual Native internal link")
    match=[x for x in row["outputs"] if x["path"]==str(binary)]
    if len(match)!=1 or any(match[0].get(k)!=v for k,v in identity(binary).items()):
        raise ValueError("actual decoder binary identity mismatch")
    argv=row["argv"]
    if "--link-facts" in argv:link=Path(argv[argv.index("--link-facts")+1])
    else:
        paths=[x.split("=",1)[1] for x in argv if x.startswith("--link-facts=")]
        if len(paths)!=1:raise ValueError("missing actual link facts")
        link=Path(paths[0])
    matching_link=[x for x in row["outputs"] if x["path"]==str(link)]
    if len(matching_link)!=1 or any(matching_link[0].get(k)!=v for k,v in identity(link).items()):
        raise ValueError("actual link facts identity mismatch")
    proof=read_json(link.read_bytes())["proof"]
    if not (proof["accepted"] and proof["validatedInputs"] and proof["validatedImage"] and
            proof["executableBytes"]==binary.stat().st_size and binary.read_bytes()[:4]==bytes([127])+b"ELF"):
        raise ValueError("actual Native executable not validated")
    return {"binary":identity(binary),"ledger":identity(ledger_path),"linkFacts":identity(link)}

def main():
    p=argparse.ArgumentParser(description=__doc__)
    for name in ("archive","decoder","decoder-ledger","directory"):
        p.add_argument("--"+name,type=Path,required=True)
    p.add_argument("--case",action="append",default=[],help="exact listed name; explicit subset, not full corpus")
    a=p.parse_args()
    archive=a.archive.resolve(strict=True);binary=a.decoder.resolve(strict=True)
    ledger=a.decoder_ledger.resolve(strict=True);provenance=verify_decoder(binary,ledger)
    listing,license,cases=open_corpus(archive)
    names={x[0] for x in cases}
    if len(a.case)!=len(set(a.case)) or not set(a.case)<=names:raise ValueError("invalid explicit case subset")
    selected=[x for x in cases if not a.case or x[0] in a.case]
    out=a.directory.resolve();out.mkdir(parents=True,exist_ok=False)
    (out/"files-toml-1.0.0").write_bytes(listing);(out/"LICENSE").write_bytes(license)
    full=not a.case
    record={"schema":"cx.native.toml-official-corpus.v1","version":VERSION,"commit":COMMIT,
            "source":URL,"archive":identity(archive),"decoder":provenance,
            "fullCorpus":full,"availableCases":len(cases),"selectedCases":len(selected),
            "selectedValid":sum(x[1] for x in selected),"selectedInvalid":sum(not x[1] for x in selected),
            "actualActions":0,"outcomes":{},"complete":False}
    def summary(): (out/"observation.json").write_text(json.dumps(record,indent=2)+"\n")
    summary()
    env={"HOME":str(out),"LC_ALL":"C","NO_COLOR":"1","PATH":str(binary.parent)}
    for name,valid,doc,_,expected_bytes in selected:
        base=out/"cases"/name;base.parent.mkdir(parents=True,exist_ok=True)
        start=time.monotonic_ns();rc=None
        try:
            result=subprocess.run([str(binary)],input=doc,capture_output=True,cwd=out,env=env,timeout=15)
            stdout,stderr,rc=result.stdout,result.stderr,result.returncode
            observed=classify(valid,rc,stdout,stderr,read_json(expected_bytes) if valid else None,len(doc))
        except subprocess.TimeoutExpired as exc:
            stdout,stderr=exc.stdout or b"",exc.stderr or b""
            observed={"outcome":"timeout"}
        except OSError as exc:
            stdout,stderr=b"",b""
            observed={"outcome":"launch-failure","detail":str(exc)}
        elapsed=time.monotonic_ns()-start
        sp=base.with_suffix(".stdout");ep=base.with_suffix(".stderr")
        sp.write_bytes(stdout);ep.write_bytes(stderr)
        row={"case":name,"expectedValid":valid,"argv":[str(binary)],"inputBytes":len(doc),"rc":rc,
             "elapsedNs":elapsed,"stdout":str(sp),"stderr":str(ep),"stdoutBytes":len(stdout),"stderrBytes":len(stderr),**observed}
        (base.with_suffix(".json")).write_text(json.dumps(row,indent=2,ensure_ascii=True)+"\n")
        with (out/"events.jsonl").open("a") as stream:stream.write(json.dumps(row,ensure_ascii=True)+"\n")
        record["actualActions"]+=1
        k=observed["outcome"];record["outcomes"][k]=record["outcomes"].get(k,0)+1
        summary()
    record["complete"]=True
    record["passed"]=record["outcomes"].get("valid-pass",0)+record["outcomes"].get("invalid-pass",0)
    record["failed"]=len(selected)-record["passed"]
    record["fullConformance"]=full and record["failed"]==0
    summary();print(json.dumps(record,indent=2))
    return 1 if record["failed"] else 0

if __name__=="__main__":raise SystemExit(main())
