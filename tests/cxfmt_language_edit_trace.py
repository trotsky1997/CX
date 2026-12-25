# SPDX-License-Identifier: Apache-2.0
import argparse
from pathlib import Path
import runpy
import tempfile

helpers = runpy.run_path(str(Path(__file__).with_name("cxfmt_editor_trace.py")))
trace, invoke = helpers["trace"], helpers["invoke"]
p = argparse.ArgumentParser(); p.add_argument("--cxfmt", required=True)
exe = p.parse_args().cxfmt
with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    cases = [
        ("template.cpp", "std::vector < std::pair<int,int> > xs;\nbool yes=a<b;",
         "std::vector<std::pair<int, int>> xs;\nbool yes = a < b;\n"),
        ("requires.cpp", "template<class T> concept C=requires(T t){t.run();};\n",
         "template <class T> concept C = requires (T t) {\n    t.run();\n};\n"),
        ("init.cpp", "int a[]={1,2};\n", "int a[] = { 1, 2 };\n"),
        ("nested.cpp", "int a[][2]={{1,2},{3,4}};\n", "int a[][2] = { { 1, 2 }, { 3, 4 } };\n"),
        ("module.cpp", "export module app;\nimport :detail;\n", "export module app;\n\nimport :detail;\n"),
        ("params.cpp2", "f:(in x:int,inout a:T,out b:T,move c:T,copy d:T,forward e:T,z:T);\n",
         "f: (in x: int, inout a: T, out b: T, move c: T, copy d: T, forward e: T, z: T);\n"),
        ("contract.cpp2", "f: (x:int) -> int pre ( x > 0 ) post<group,flag>(result > x) = {\n}\n",
         "f: (x: int) -> int pre(x > 0) post<group, flag>(result > x) = {\n}\n"),
        ("imports.cpp2", "export   module app . core ;\nexport import : detail ;\n",
         "export module app.core;\n\nexport import :detail;\n"),
        ("objects.cpp2", "first:int=1; second:int=first+2;", "first: int = 1;\nsecond: int = first + 2;\n"),
        ("mixed.cpp2", "x:int=0;\nsum:(in a:int,in b:int)->int={return a+b;}\n",
         "x: int = 0;\nsum: (in a: int, in b: int) -> int = {\n    return a + b;\n}\n"),
    ]
    for name, before, after in cases:
        file = root / name; file.write_bytes(before.encode()); trace(exe, root, file, after.encode())
    file = root / "anno.capnp"
    source = ('@0xabcdef; annotation note @0xdead (struct,field):Text;\n'
              'struct Outer{$note("a # b");value @0:Text $meta.note("x");}\n'
              'const grid :List(List(Int16))=[[1,2],[3,4]];\nconst number :Float64=-1e-3;\n')
    file.write_bytes(source.encode())
    row = invoke(exe, root, file)
    for token in ('$note("a # b")', '$meta.note("x")', '[[1, 2], [3, 4]]', '-1e-3'):
        assert token in row["text"], row
    assert row["changed"]; trace(exe, root, file, row["text"].encode())
    file = root / "range.cpp2"
    before = b"a:int=1;\nb:int=2;\nc:int=3;\n"
    expected = b"a:int=1;\nb: int = 2;\nc:int=3;\n"
    file.write_bytes(before)
    trace(exe, root, file, expected, "--start-byte", 10, "--end-byte", 15)
