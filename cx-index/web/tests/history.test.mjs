import test from "node:test";
import assert from "node:assert/strict";
import fs from "node:fs/promises";
import {historyProjection,historySearch} from "../history.mjs";
const fixture=JSON.parse(await fs.readFile(new URL("../../fixtures/snapshot-cursor-contract.json",import.meta.url),"utf8"));
test("shared input S1/S2 keeps exact revision, ABI, source and independent coverage",()=>{
 const a=historyProjection(fixture,"input-S1"),b=historyProjection(fixture,"input-S2");
 assert.equal(a.kind,"history");assert.equal(b.kind,"history");
 assert.equal(a.releases.length,3);assert.equal(b.releases.length,4);
 const c1=a.releases.find(r=>r.id==="C-r1"),c2=b.releases.find(r=>r.id==="C-r2");
 assert.deepEqual([c1.coordinate,c1.revision,c1.abi,c1.sources],[c2.coordinate,"r1","abi-one",["fixture-c-r1"]]);
 assert.deepEqual([c2.revision,c2.abi,c2.sources],["r2","abi-two",["fixture-c-r2"]]);
 assert.ok(a.sources.every(s=>s.history==="unknown"&&s.target==="unknown"));
 assert.equal(a.coverage,"partial");assert.equal(b.coverage,"partial");
 assert.equal(new URLSearchParams(historySearch(b.selected)).get("snapshot"),b.selected);
 console.log("Observed input projections: S1 records="+a.releases.length+" sources="+a.sources.length+" S2 records="+b.releases.length+" sources="+b.sources.length+" revision="+c1.revision+"→"+c2.revision+" ABI="+c1.abi+"→"+c2.abi);
});
test("unavailable snapshot or oversized input is explicit, no silent latest fallback",()=>{
 assert.equal(historyProjection(fixture,"missing").reason,"snapshot");
 assert.equal(historyProjection({format:"unknown"},"input-S1").reason,"format");
 const copy=structuredClone(fixture);copy.snapshots.S1.records=Array(101).fill(copy.snapshots.S1.records[0]);
 assert.equal(historyProjection(copy,"input-S1").reason,"scope");
});
