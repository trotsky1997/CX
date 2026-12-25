import assert from "node:assert/strict"
import fs from "node:fs"
import {execFileSync} from "node:child_process"
execFileSync(process.execPath,["build.mjs"],{stdio:"inherit"})
const read=file=>fs.readFileSync("dist/"+file,"utf8")
const config=JSON.parse(fs.readFileSync("../manual/docs.json","utf8"))
const project=JSON.parse(fs.readFileSync("project.json","utf8"))
const search=JSON.parse(read("search.json"))
const sections=["docs","guides","reference"]
for(const language of config.navigation.languages){
  const zh=language.language!=="en", base=zh?"zh/":""
  const home=read(base+"index.html")
  for(const s of sections){
    assert.match(home,new RegExp('data-section="'+s+'"'))
    const index=read(base+s+"/index.html")
    assert.match(index,new RegExp('data-section="'+s+'"[^>]*aria-current="page"'))
    assert.ok(index.includes("chapter-grid"))
    assert.ok(index.includes("chapter-card"))
    assert.ok(index.includes(project.origin+(zh?"":"zh/")+s+"/"))
    assert.ok(index.includes('data-open-search'))
  }
  for(const file of language.groups.flatMap(g=>g.pages)){
    const id=file.split("/").at(-1), route=base+"guide/"+(id==="index"?"":id+"/")
    const page=read(route+"index.html")
    const row=search.find(p=>p.path===route)
    assert.ok(row && row.zh===zh && sections.includes(row.section) && row.sectionTitle)
    assert.ok(page.includes('data-section="'+row.section+'"'))
    assert.ok(page.includes('aria-current="location"'))
    assert.ok(page.includes('class="chapters"')&&page.includes('class="desktopchapters"'))
    assert.ok(page.includes('class="contents"')&&page.includes('class="menu"'))
    const index=read(base+row.section+"/index.html")
    assert.ok(index.includes('href="'+(zh?'../../zh/':'../')+'guide/'+(id==="index"?"":id+"/")+'"'))
    if(page.includes('class="code"')) assert.ok(page.includes('class="copy"'))
    if(id==="index" && project.name==="CX") {assert.ok(page.includes("manual-cards"));assert.ok(!page.includes("<Card "));}
    if(id==="setup") assert.ok(page.includes('class="copy"'))
  }
}
assert.match(read("app.js"),/navigator\.clipboard\.writeText\(source\.textContent\)/)
assert.match(read("style.css"),/@media\(max-width:750px\)\{\.chapter-grid\{grid-template-columns:1fr\}/)
if(project.name==="CX") for(const f of ["install.sh","install.ps1"])assert.ok(fs.statSync("dist/"+f).isFile())
console.log(project.name,"site navigation, bilingual routes, search categories, code copy and install fixture passed")
