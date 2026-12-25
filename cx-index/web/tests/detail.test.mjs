import test from "node:test";
import assert from "node:assert/strict";
import fs from "node:fs/promises";
import {readState,toSearch,detail,detailTabs} from "../model.mjs";
const route=(id,tab="readme",snapshot="fixture-local-01")=>readState("?view=package&id="+encodeURIComponent(id)+"&tab="+tab+"&snapshot="+snapshot);
test("same name detail routes retain source, revision, target, tab and snapshot",()=>{
 const a=route("fixture-vcpkg-default-fmt","variants"),b=route("fixture-conan-center-fmt","dependencies");
 assert.deepEqual(readState(toSearch(a)),a);assert.deepEqual(readState(toSearch(b)),b);
 const x=detail(a),y=detail(b);
 assert.equal(x.row.revision,"1");assert.equal(x.info.variants[0].target,"linux-x64");
 assert.equal(y.row.revision,"fixture-recipe");assert.equal(y.info.variants,null);assert.equal(y.info.dependencies,null);
 assert.notEqual(x.row.id,y.row.id);assert.equal(x.snapshotId,y.snapshotId);
});
test("detail invalid routes differ from partial unobserved records",()=>{
 assert.equal(detail(route("fixture-no-record")).kind,"unobserved");
 assert.equal(detail(route("fixture-vcpkg-default-fmt","readme","stale")).field,"snapshot");
 assert.equal(detail(route("fixture-vcpkg-default-fmt","other")).field,"tab");
 assert.equal(detail(route("x")).field,"id");
 assert.equal(detail(route("fixture-"+ "a".repeat(200))).field,"id");
});
test("fixture tabs report historical, empty, unresolved, and unknown metadata distinctly",()=>{
 const x=detail(route("fixture-cx-native-cx-core"));
 assert.equal(x.info.versions[1].status,"withdrawn");assert.deepEqual(x.info.dependencies,[]);
 assert.equal(x.info.features[0].name,"core");
 const y=detail(route("fixture-vcpkg-default-fmt"));
 assert.equal(y.info.dependencies[0].resolution,"unresolved");assert.equal(y.info.features,null);
 assert.equal(detailTabs.length,6);
});
test("detail markup/source holds semantic navigation and text-only rendering",async()=>{
 const html=await fs.readFile(new URL("../index.html",import.meta.url),"utf8");
 const js=await fs.readFile(new URL("../app.mjs",import.meta.url),"utf8");
 const css=await fs.readFile(new URL("../style.css",import.meta.url),"utf8");
 assert.match(html,/aria-label="Package sections"/);assert.match(html,/aria-label="Package metadata"/);
 assert.match(js,/aria-current","page"/);assert.match(js,/textContent/);assert.doesNotMatch(js,/\.innerHTML|insertAdjacentHTML/);
 assert.match(js,/Installation unavailable/);assert.match(js,/cell\.scope="col"/);
 assert.match(css,/\.detail-layout\{grid-template-columns:minmax\(0,1fr\)/);
});
