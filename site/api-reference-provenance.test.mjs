// SPDX-License-Identifier: Apache-2.0
import assert from "node:assert/strict"
import fs from "node:fs"
import os from "node:os"
import path from "node:path"
import {fileURLToPath} from "node:url"
import {execFileSync,spawnSync} from "node:child_process"
import {renderPublicReference} from "./api-reference.mjs"

const repo=path.resolve(path.dirname(fileURLToPath(import.meta.url)),"..")
const generator=path.join(repo,"tools/docs_public_index.py")
const tmp=fs.mkdtempSync(path.join(os.tmpdir(),"cx-reference-provenance-"))
const fixture={schema:1,analysis:"clang-ast",private:false,target:"linux-x64",
  compiler:{version:"fixture-tool"},packages:[{id:"p",name:"p",version:"1.0",modules:["m"]}],
  symbols:[{exported:true,package:"p",module:"m",qualified:"f",usr:"fixture-f",anchor:"f-1",
    kind:"Function",signature:"int f()",type:"int()",sourcePath:"src/名 #%(a)'!.cppm",line:7}]}
const base="https://example.invalid/repo/blob/revision"
const py=process.env.PYTHON||"python3"
let id=0
function produce(data,sourceBase){
  const src=path.join(tmp,"input-"+id+".json"),out=path.join(tmp,"index-"+id++ +".json")
  fs.writeFileSync(src,JSON.stringify(data))
  const args=[generator,src,"--out",out]
  if(sourceBase!==null)args.push("--source-base",sourceBase)
  const result=spawnSync(py,args,{encoding:"utf8"})
  return {result,out}
}
function valid(data,sourceBase){
  const {result,out}=produce(data,sourceBase)
  assert.equal(result.status,0,result.stderr)
  return JSON.parse(fs.readFileSync(out,"utf8"))
}
const coordinate=index=>index.packages[0].modules[0].symbols[0].overloads[0].source
try{
  const index=valid(fixture,base+"/")
  const expected=base+"/src/%E5%90%8D%20%23%25%28a%29%27%21.cppm#L7"
  assert.equal(coordinate(index).url,expected)
  const output=renderPublicReference(index)
  const view=JSON.parse(output.get("reference.json")),search=JSON.parse(output.get("search.json"))
  assert.equal(view.provenance.sourceBase,base)
  assert.equal(search.sourceBase,base)
  assert.equal(search.entries.find(x=>x.kind==="overload").source.url,expected)
  assert.ok(output.get("p0-m0-s0.html").includes(expected))
  const local=valid(fixture,null)
  assert.equal(coordinate(local).url,null)
  assert.equal(JSON.parse(renderPublicReference(local).get("reference.json")).provenance.sourceBase,null)
  for(const mutate of [
    i=>{coordinate(i).url=expected.replace("example.invalid","other.invalid")},
    i=>{coordinate(i).url=expected.replace("#L7","#L8")},
    i=>{coordinate(i).url=expected.replace("src/","other/")},
    i=>{coordinate(i).url=null},
    i=>{i.provenance.sourceBase=null},
    i=>{coordinate(i).path="src/bad\nfile.cppm"}
  ]) {
    const bad=structuredClone(index);mutate(bad)
    assert.throws(()=>renderPublicReference(bad),/Source URL disagrees|Invalid source path/)
  }
  const huge=structuredClone(fixture);huge.symbols[0].line=2**53
  const unknown=valid(huge,base)
  assert.deepEqual(coordinate(unknown),{path:null,line:null,url:null,status:"unknown"})
  assert.ok(renderPublicReference(unknown).get("p0-m0-s0.html").includes("Source location unknown"))
  for(const sourceBase of [base+"?q=1",base+"#frag",base+"?",base+"#",base+"\n",base+"\\dir"," https://example.invalid/revision"]){
    const {result,out}=produce(fixture,sourceBase)
    assert.equal(result.status,1)
    assert.ok(!fs.existsSync(out))
  }
  for(const badPath of ["src/bad\nfile.cppm","src/bad\0file.cppm"]){
    const bad=structuredClone(fixture);bad.symbols[0].sourcePath=badPath
    const {result,out}=produce(bad,base)
    assert.equal(result.status,1)
    assert.ok(!fs.existsSync(out))
  }
  console.log("Public reference source-coordinate generator/viewer agreement passed")
} finally {fs.rmSync(tmp,{recursive:true,force:true})}
