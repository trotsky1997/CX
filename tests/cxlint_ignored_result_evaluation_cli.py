# SPDX-License-Identifier: Apache-2.0
"""Verify the actual CLI edit with a counter in the compiled before/after program."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile

p = argparse.ArgumentParser()
p.add_argument("--cxlint", type=Path, required=True)
p.add_argument("--cxx", type=Path, required=True)
opt = p.parse_args()
with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp); source = root / "program.cpp"
    statement = b"/* keep */ tick() /* side effect */;"
    original = (b"int count; int tick(){return ++count;}\n" +
                b"int main(){ " + statement + b" return count == 1 ? 0 : 7; }\n")
    source.write_bytes(original)
    pos = original.index(statement)
    expr = original.index(b"tick()", pos)
    fact = {"path":str(source), "kind":"ignored-result", "nonvoid":True, "nodiscard":False,
            "standaloneExpressionStatement":True, "expression":{"offset":expr,"length":6},
            "statement":{"offset":pos,"length":len(statement)}}
    facts = root / "facts.json"
    facts.write_text(json.dumps({"format":"cx-lint-typed-facts/1","facts":[fact]}))
    data = subprocess.check_output([opt.cxlint.resolve(),"--json","--checks","cx.ignored-result",
                                    "--typed-facts",facts,source],cwd=root)
    report = json.loads(data)
    assert not report["diagnostics"] and len(report["findings"])==1
    edit = report["findings"][0]["edit"]
    assert edit["offset"]==pos and edit["length"]==len(statement)
    replacement = edit["replacement"].encode()
    assert replacement == statement.replace(b"tick()",b"(void)(tick())")
    assert source.read_bytes()==original
    for name, content in (("before",original),("after",original[:pos]+replacement+original[pos+len(statement):])):
        source.write_bytes(content)
        exe=root/(name+".exe")
        subprocess.run([opt.cxx.resolve(),str(source),"-o",str(exe)],check=True,cwd=root)
        subprocess.run([exe],check=True,cwd=root)
