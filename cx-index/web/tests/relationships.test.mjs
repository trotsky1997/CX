import test from "node:test";
import assert from "node:assert/strict";
import {relationshipFixture as fixture} from "../relationship-fixture.mjs";
import {relationships} from "../relationships.mjs";
const id="fixture-cx-native-cx-core", snap=fixture.snapshotId;
test("direct and reverse bounded graph preserves explicit source IDs and unknown observations",()=>{
 const out=relationships(fixture,id,snap),incoming=relationships(fixture,id,snap,{direction:"in"});
 assert.deepEqual(out.rows.map(e=>e.id),["edge-core-fmt","edge-core-other","edge-fmt-helper"]);
 assert.deepEqual(out.rows.map(e=>e.resolution),["fixture relationship","unknown","unresolved"]);
 assert.equal(out.rows[0].condition,"target=linux-x64");assert.equal(out.rows[1].role,null);
 assert.deepEqual(incoming.rows.map(e=>e.id),["edge-demo-core","edge-conan-core"]);
 assert.equal(out.provenance.sourceId,"fixture-rel-source-cx");assert.equal(out.provenance.checkpoint,"test-r1");
 assert.equal(out.coverage,"partial");assert.equal(incoming.coverage,"partial");
 console.log("Observed projection out="+out.rows.length+" in="+incoming.rows.length+" expanded="+out.expanded+" unknown="+out.rows.filter(e=>e.resolution==="unknown").length+" unresolved="+out.rows.filter(e=>e.resolution==="unresolved").length);
});
test("depth and row caps mark truncation, unknown target never expanded, cycle terminates",()=>{
 const depth=relationships(fixture,id,snap,{depth:1}),limited=relationships(fixture,id,snap,{limit:1});
 assert.equal(depth.rows.length,2);assert.equal(depth.truncated,true);
 assert.equal(limited.rows.length,1);assert.equal(limited.truncated,true);
 const cyclic=structuredClone(fixture);cyclic.observations.push({id:"back",owner:"fixture-vcpkg-default-fmt",target:id,name:"cx-core",unresolved:false});
 const r=relationships(cyclic,id,snap,{depth:4});
 assert.equal(r.rows.length,4);assert.equal(r.expanded,2);assert.equal(r.truncated,false);
 assert.equal(relationships(fixture,"missing",snap).kind,"unobserved");
 assert.equal(relationships(fixture,id,"stale").reason,"snapshot");
 assert.equal(relationships(fixture,id,snap,{limit:51}).reason,"bounds");
 console.log("Observed depth truncated="+depth.truncated+" row truncated="+limited.truncated+" cyclic expanded="+r.expanded);
});
test("relationship panel retains prior catalog observation and exposes labeled scrollable alternative",async()=>{
 const {readFile}=await import("node:fs/promises");
 const source=await readFile(new URL("../app.mjs",import.meta.url),"utf8");
 assert.match(source,/Catalog fixture observations/);
 assert.match(source,/Separate synthetic relationship test fixture/);
 assert.match(source,/alternative\.tabIndex=0/);
 assert.match(source,/title\.textContent\+" table \(scrollable\)"/);
});
