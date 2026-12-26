#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual Native CSV byte record state machine and roundtrip oracle."""
import argparse
from collections import Counter
import csv
import io
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile
import time

def record_bytes(fields,quotes,terminate):
    encoded=[]
    for field,quoted in zip(fields,quotes):
        if quoted:encoded.append(b'"'+field.replace(b'"',b'""')+b'"')
        else:
            assert not any(x in field for x in b'",\r\n')
            encoded.append(field)
    return b','.join(encoded)+(b'\r\n' if terminate else b'')

def program():
    # Independent Python csv parser witnesses the declared quoted content;
    # the concrete record profile preserves the source quote form.
    cases=[
        ([b"A",b"b,c",b'x"y',b"m\r\nn",bytes([0xc3,0xa9])],[False,True,True,True,False],True),
        ([b"a",b"b",b"c"],[False,False,False],False),
        ([b"",b"x",b""],[False,False,False],True),
        ([b"",b""],[True,False],False),
        ([b'"',b'""',b','],[True,True,True],True),
        ([b"\r",b"\n",b"\r\n"],[True,True,True],False),
        ([b" ",b" a ",b" "],[False,True,False],True),
        ([b"quoted",b"plain"],[True,False],False),
        ([bytes([0xe4,0xb8,0xad]),bytes([0xf0,0x9f,0x98,0x80])],[True,False],True),
        ([b"a",b"b",b"c",b"d",b"e",b"f",b"g",b"h"],[False]*8,True),
        ([b"X"*62],[False],True),
        ([b'"'*31],[True],False),
    ]
    malformed=[
        (b'a"b',"unexpected_quote",1),(b'"x"z',"unexpected_after_quote",3),
        (b'"x',"truncated_quote",2),(b"x\r","truncated_crlf",2),
        (b"x\rz","invalid_line_end",2),(b"x\n","invalid_line_end",1),
        (b"x\r\ny","trailing_record",3),(b",,,,,,,,","capacity",8),
        (b"x\x00","invalid_character",1),(b'"\x7f"',"invalid_character",1),
    ]
    counts=Counter()
    lines=['#include "core_scalar_csv_unit.cpp"','int main(){',
           'if(scalar_csv_unit()!=0)return 90;',
           'cx::ByteBuffer in;cx::ByteBuffer out;cx::ScalarCsvRecord record;cx::ScalarCsvWork work;',
           'int length=-1;bool quoted=false;unsigned int byte=99u;']
    def require(expr):
        lines.append(f'if(!({expr}))return 91;')
    for fields,quotes,terminate in cases:
        raw=record_bytes(fields,quotes,terminate)
        assert len(raw)<=64
        parsed=list(csv.reader(io.StringIO(raw.decode("latin1"),newline=""),strict=True))
        assert parsed==[[x.decode("latin1") for x in fields]],(raw,parsed)
        total=sum(map(len,fields));escapes=sum(x.count(b'"') for x,q in zip(fields,quotes) if q)
        lines.append("in.clear();")
        for x in raw:require(f'in.try_append({x}u)')
        require('record.decode(in,work)==cx::ScalarCsvStatus::ok')
        require(f'record.field_count()=={len(fields)}&&record.payload_size()=={total}&&work.bytes_read=={len(raw)}&&work.bytes_written=={total}&&work.fields=={len(fields)}')
        require(f'work.quote_bytes=={raw.count(bytes([34]))}&&work.quoted_fields=={sum(quotes)}&&work.escaped_quotes=={escapes}&&work.record_terminators=={int(terminate)}&&work.error_offset==-1')
        for i,(data,quote) in enumerate(zip(fields,quotes)):
            require(f'record.field_info({i},length,quoted)&&length=={len(data)}&&quoted=={str(quote).lower()}')
            for j,x in enumerate(data):require(f'record.try_byte({i},{j},byte)&&byte=={x}u')
            lines.append('byte=99u;')
            require(f'!record.try_byte({i},{len(data)},byte)&&byte==99u')
        require(f'record.encode(out,{str(terminate).lower()},work)==cx::ScalarCsvStatus::ok&&scalar_csv_same(in,out)')
        require(f'work.bytes_read=={total}&&work.bytes_written=={len(raw)}&&work.fields=={len(fields)}&&work.quote_bytes=={raw.count(bytes([34]))}&&work.quoted_fields=={sum(quotes)}&&work.escaped_quotes=={escapes}&&work.record_terminators=={int(terminate)}&&work.error_offset==-1')
        counts["validRecords"]+=1;counts["decodeInputBytes"]+=len(raw);counts["decodedPayloadBytes"]+=total
        counts["fields"]+=len(fields);counts["quoteBytes"]+=raw.count(bytes([34]));counts["quotedFields"]+=sum(quotes)
        counts["escapedQuotes"]+=escapes;counts["recordTerminators"]+=int(terminate)
        counts["encodePayloadReads"]+=total;counts["encodedBytes"]+=len(raw)
    # The final successful quoted boundary record remains the owned output
    # across every failed decode.
    for raw,status,offset in malformed:
        lines.append('in.clear();')
        for x in raw:require(f'in.try_append({x}u)')
        require(f'record.decode(in,work)==cx::ScalarCsvStatus::{status}&&work.error_offset=={offset}')
        require('record.field_count()==1&&record.payload_size()==31&&record.try_byte(0,30,byte)&&byte==34u')
        counts["malformedRefusals"]+=1
    lines.append('return 42;}')
    return "\n".join(lines)+"\n",counts

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--cxc",type=Path,required=True);p.add_argument("--work",type=Path,required=True)
    p.add_argument("--receipts",type=Path,required=True);p.add_argument("--strace",default="strace")
    args=p.parse_args();cxc=args.cxc.resolve(strict=True);sdk=cxc.parent.parent
    tests=Path(__file__).resolve().parent;support=tests.parent/"support"
    args.work.mkdir(parents=True,exist_ok=True);args.receipts.mkdir(parents=True,exist_ok=True)
    receipts=args.receipts.resolve()
    with tempfile.TemporaryDirectory(prefix="s32-scalar-csv-",dir=args.work) as td:
        root=Path(td).resolve();source=root/"csv.cpp"
        generated,counts=program();source.write_text(generated);(receipts/"csv.cpp").write_text(generated)
        flags=["--backend=native","--target=linux","--compile-device=cpu","-std=c++23","-O0",
               "-nostdinc","-nostdinc++",f"--sysroot={sdk/'sysroot'}","-I",str(support),"-I",str(tests)]
        observations=[]
        def invoke(label,command,status):
            trace=receipts/(label+".trace");start=time.monotonic_ns()
            run=subprocess.run([args.strace,"-f","-s","8192","-e","trace=execve,openat,connect","-o",str(trace),*map(str,command)],
                cwd=root,env={**os.environ,"NO_COLOR":"1","LC_ALL":"C"},capture_output=True,text=True,timeout=240)
            (receipts/(label+".stdout")).write_text(run.stdout);(receipts/(label+".stderr")).write_text(run.stderr)
            rows=[r for r in trace.read_text().splitlines() if "execve(" in r and re.search(r"= 0$",r)]
            assert run.returncode==status,(label,run.returncode,run.stdout,run.stderr)
            assert len(rows)==1 and str(command[0]) in rows[0],rows
            observations.append({"step":label,"exit":run.returncode,"elapsedNs":time.monotonic_ns()-start,"exec":rows})
        obj=root/"csv.obj";deps=receipts/"csv.dependencies.json"
        invoke("compile",[cxc,*flags,f"--dependency-facts={deps}","-c",source,"-o",obj],0)
        dep=json.loads(deps.read_text());assert dep["accepted"] and dep["source"]==str(source)
        paths={row["path"] for row in dep["inputs"]}
        for header in ("scalar_csv.hpp","byte_buffer.hpp","byte_storage.hpp"):
            assert str(support/"cx/core"/header) in paths,(header,paths)
        assert obj.is_file() and obj.stat().st_size>0
        exe=root/"csv.exe";facts=receipts/"csv.link.json"
        invoke("link",[cxc,obj,"--backend=native","--compile-device=cpu","--linker=cxclinker",
                       f"--sysroot={sdk/'sysroot'}","--link-facts",facts,"-o",exe],0)
        proof=json.loads(facts.read_text())["proof"]
        assert proof["accepted"] and proof["validatedImage"] and proof["executableBytes"]==exe.stat().st_size
        invoke("run",[exe],42)
        print(json.dumps({"unitCases":22,"modelWork":counts,"objectBytes":obj.stat().st_size,
                          "imageBytes":exe.stat().st_size,"dependencyFacts":dep,"linkProof":proof,
                          "observations":observations}))
if __name__=="__main__":main()

