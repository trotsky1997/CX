// SPDX-License-Identifier: Apache-2.0
import assert from "node:assert/strict"
import fs from "node:fs"
import os from "node:os"
import path from "node:path"
import {fileURLToPath} from "node:url"
import {execFileSync,spawnSync} from "node:child_process"
import {renderPublicReference} from "./api-reference.mjs"

const repo=path.resolve(path.dirname(fileURLToPath(import.meta.url)),"..")
const tmp=fs.mkdtempSync(path.join(os.tmpdir(),"cx-public-reference-"))
const input=path.join(tmp,"api.json"), indexPath=path.join(tmp,"public.json"), output=path.join(tmp,"site")
const renderer=path.join(repo,"site/api-reference.mjs")
const py=process.env.PYTHON||"python3"
try {
  // Synthetic CX doc contract fixture from the generator's own regression.
  // Run the actual Python generator to produce the renderer input.
  execFileSync(py,["-c",`import json,runpy,sys
fixture=runpy.run_path(sys.argv[1])["FIXTURE"]
fixture["symbols"][0]["comment"]='<script>should-not-render</script>'
fixture["symbols"][1]["signature"]=None
fixture["symbols"][1]["type"]=None
fixture["symbols"][1].pop("sourcePath")
with open(sys.argv[2],"w") as f: json.dump(fixture,f)`,
    path.join(repo,"tests/docs_public_index.py"),input])
  const base="https://example.invalid/repo/blob/revision"
  execFileSync(py,[path.join(repo,"tools/docs_public_index.py"),input,"--out",indexPath,"--source-base",base])
  const index=JSON.parse(fs.readFileSync(indexPath,"utf8"))
  execFileSync(process.execPath,[renderer,indexPath,output])
  const read=name=>fs.readFileSync(path.join(output,name),"utf8")
  const data=JSON.parse(read("reference.json")), search=JSON.parse(read("search.json"))
  assert.equal(search.format,"cx-public-reference-search/1")
  const pkg=data.packages[0], module=pkg.modules.find(m=>m.name==="pkg_widgets")
  assert.equal(pkg.version,"0.1.0")
  assert.equal(data.provenance.target,"linux-x64")
  assert.equal(module.symbols.length,1)
  const symbol=module.symbols[0]
  assert.equal(symbol.qualified,"geometry::area")
  assert.equal(symbol.overloads.length,2)
  assert.ok(read("index.html").includes(module.href))
  assert.ok(read(module.href).includes(symbol.href))
  const html=read(symbol.href)
  for (const overload of symbol.overloads) {
    assert.ok(html.includes('id="'+overload.anchor+'"'))
    const entry=search.entries.find(row=>row.kind==="overload" && row.usr===overload.usr)
    assert.equal(entry.href,symbol.href+"#"+overload.anchor)
    assert.equal(entry.version,pkg.version)
    assert.equal(entry.target,"linux-x64")
  }
  assert.ok(html.includes(base+"/src/widget.cppm#L4"))
  assert.ok(html.includes("Signature unknown"))
  assert.ok(html.includes("Source location unknown"))
  assert.ok(html.includes("&lt;script&gt;should-not-render&lt;/script&gt;"))
  assert.ok(!html.includes("<script>should-not-render"))
  const empty=pkg.modules.find(m=>m.name==="empty")
  assert.ok(read(empty.href).includes("completeness is unknown"))
  for (const file of fs.readdirSync(output))
    assert.ok(!read(file).includes("geometry::hidden"),file)
  const original=read("index.html")
  assert.notEqual(spawnSync(process.execPath,[renderer,indexPath,output]).status,0)
  assert.equal(read("index.html"),original)
  const privateIndex=structuredClone(index);privateIndex.provenance.private=true
  assert.throws(()=>renderPublicReference(privateIndex),/Public compiler index required/)
  const unsafe=structuredClone(index)
  unsafe.packages[0].modules[1].symbols[0].overloads.find(o=>o.source.status==="reported").source.url="javascript:alert(1)"
  assert.throws(()=>renderPublicReference(unsafe),/Invalid source URL/)
  console.log("Actual Python generator -> Node public-reference pages/data/search contract fixture passed")
} finally {fs.rmSync(tmp,{recursive:true,force:true})}
