// SPDX-License-Identifier: Apache-2.0
// Synthetic symbol-index producer contract; no genuine export extraction.
import assert from "node:assert/strict"
import fs from "node:fs"
import os from "node:os"
import path from "node:path"
import {fileURLToPath} from "node:url"
import {spawnSync} from "node:child_process"
import {renderPublicReference} from "./api-reference.mjs"

const repo=path.resolve(path.dirname(fileURLToPath(import.meta.url)),"..")
const work=fs.mkdtempSync(path.join(os.tmpdir(),"cx-overload-identity-"))
const generator=path.join(repo,"tools/docs_public_index.py")
const fixture={
  schema:1,analysis:"clang-ast",private:false,target:"linux-x64",compiler:{version:"fixture-tool"},
  packages:[{id:"widgets",name:"widgets",version:"1.0.0",modules:["widgets"]}],
  symbols:[
    {package:"widgets",module:"widgets",qualified:"geometry::area",kind:"Function",usr:"fixture-int",
      anchor:"s-area%α",signature:"int area(int)",type:"int (int)",exported:true},
    {package:"widgets",module:"widgets",qualified:"geometry::area",kind:"Function",usr:"fixture-double",
      anchor:"s-area(double)",signature:"double area(double)",type:"double (double)",exported:true}
  ]
}
const py=process.env.PYTHON||"python3"
let count=0
function produce(data){
  const input=path.join(work,"input"+count+".json"),out=path.join(work,"index"+count+".json")
  ++count;fs.writeFileSync(input,JSON.stringify(data))
  const result=spawnSync(py,[generator,input,"--out",out],{encoding:"utf8"})
  return {result,out}
}
try{
  const good=produce(fixture)
  assert.equal(good.result.status,0,good.result.stderr)
  const input=JSON.parse(fs.readFileSync(good.out,"utf8"))
  const files=renderPublicReference(input)
  const view=JSON.parse(files.get("reference.json"))
  const search=JSON.parse(files.get("search.json"))
  const symbol=view.packages[0].modules[0].symbols[0]
  assert.equal(symbol.overloads.length,2)
  for(const original of fixture.symbols){
    const overload=symbol.overloads.find(o=>o.usr===original.usr)
    assert.equal(overload.anchor,original.anchor)
    assert.equal(overload.signature,original.signature)
    assert.ok(files.get(symbol.href).includes('id="'+original.anchor+'"'))
    const href=symbol.href+"#"+encodeURIComponent(original.anchor)
    const entry=search.entries.find(r=>r.kind==="overload"&&r.usr===original.usr)
    assert.equal(entry.href,href)
    assert.ok(files.get(symbol.href).includes('href="#'+encodeURIComponent(original.anchor)+'"'))
  }
  for(const invalid of ["s-space here","s-tab\there","s-line\nnext","s-nbsp\u00a0here",
                        "s-nel\u0085here","s-bom\ufeffhere","s-del\u007fhere","s-nul\u0000here"]){
    const bad=structuredClone(fixture)
    bad.symbols[0].anchor=invalid
    const {result,out}=produce(bad)
    assert.notEqual(result.status,0,`generator accepted ${JSON.stringify(invalid)}`)
    assert.match(result.stderr,/invalid overload anchor/)
    assert.equal(fs.existsSync(out),false,"artifact created for invalid identity")
    const malformed=structuredClone(input)
    malformed.packages[0].modules[0].symbols[0].overloads[0].anchor=invalid
    assert.throws(()=>renderPublicReference(malformed),/Duplicate or invalid overload identity/)
  }
  // Retain producer's composite identity scope and global anchor uniqueness.
  const duplicate=structuredClone(fixture)
  duplicate.symbols[1].anchor=duplicate.symbols[0].anchor
  const invalid=produce(duplicate)
  assert.notEqual(invalid.result.status,0)
  assert.equal(fs.existsSync(invalid.out),false)
  console.log("Actual Python generator and Node overload anchor contract passed")
}finally{fs.rmSync(work,{recursive:true,force:true})}
