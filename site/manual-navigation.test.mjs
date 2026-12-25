// SPDX-License-Identifier: Apache-2.0
import assert from "node:assert/strict"
import fs from "node:fs"
import {manualLanguages} from "./manual-navigation.mjs"

const config=JSON.parse(fs.readFileSync(new URL("../manual/docs.json",import.meta.url),"utf8"))
const actual=manualLanguages(config)
const pageIds=lang=>lang.groups.flatMap(g=>g.pages)
assert.equal(actual[0].language,"en")
assert.equal(actual[1].language,"zh-CN")
assert.ok(pageIds(actual[0]).length>0)
assert.deepEqual(new Set(pageIds(actual[0])),new Set(pageIds(actual[1]).map(f=>f.slice(3))))
const reversed=structuredClone(config)
reversed.navigation.languages.reverse()
assert.deepEqual(manualLanguages(reversed),actual)

function rejects(mutate, message) {
  const fixture=structuredClone(config)
  mutate(fixture.navigation.languages)
  assert.throws(()=>manualLanguages(fixture),message)
}
const at=(languages,locale)=>languages.find(l=>l.language===locale)
rejects(l=>l.push(structuredClone(at(l,"en"))), /Duplicate manual locale en/)
rejects(l=>{at(l,"zh-CN").language="es"}, /Unsupported manual locale/)
rejects(l=>{l.splice(l.findIndex(x=>x.language==="zh-CN"),1)}, /Missing bilingual manual locale/)
rejects(l=>{at(l,"zh-CN").groups[0].pages[0]="index"}, /Manual page prefix disagrees with locale zh-CN/)
rejects(l=>{at(l,"en").groups[0].pages[0]="zh/index"}, /Manual page prefix disagrees with locale en/)
rejects(l=>{at(l,"en").groups.push({group:"Duplicate",pages:["index"]})}, /Duplicate manual page en\/index/)
rejects(l=>{at(l,"zh-CN").groups[0].pages=at(l,"zh-CN").groups[0].pages.filter(f=>f!=="zh/index")}, /Missing manual index zh-CN/)
rejects(l=>{at(l,"zh-CN").groups.push({group:"Extra",pages:["zh/extra"]})}, /Missing translated manual page en\/extra/)
rejects(l=>{at(l,"en").groups.push({group:"Extra",pages:["extra"]})}, /Missing translated manual page zh-CN\/extra/)
console.log("CX manual navigation: "+pageIds(actual[0]).length+" English/Chinese route pairs; reversed locales and 9 malformed fixtures pass")
