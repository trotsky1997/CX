// Explicit opt-in replay of unmodified response JSONL produced by actual C++
// SDK App/TestClient and reader tests. No fake server or real socket.
import test from "node:test";
import assert from "node:assert/strict";
import fs from "node:fs/promises";
import {getCurrent,getPackages,nextPackageQuery,getPackageDetail,getReleases,nextReleaseQuery,getReleaseDetail} from "../current-api.mjs";
const root=process.env.CX_INDEX_NATIVE_EVIDENCE_ROOT;
const load=async path=>(await fs.readFile(root+"/"+path,"utf8")).trim().split("\n").map(line=>JSON.parse(line));
const response=(body,status=200,media="application/json")=>({status,headers:{get:()=>media},json:async()=>body});
test("native response boundary replay: current independently then pinned S1 package/release chain",{skip:!root},async()=>{
 const currents=await load("cx-index-sqlite-app-stage/actual-current-corrected/actual-unit.stdout");
 const current=currents.find(x=>x.state==="pinned-A").body;
 const c=await getCurrent(async path=>{assert.equal(path,"/api/v1/snapshots/current");return response(current);});
 assert.equal(c.kind,"current");assert.equal(c.value.snapshotId,"A");
 // Different native fixture, no false shared pin with the A/B current test.
 const packages=await load("cx-index-sqlite-app-stage/actual-packages/native.out");
 const details=await load("cx-index-sqlite-detail-stage/actual-detail-route-corrected/native.out");
 const releases=await load("cx-index-sqlite-release-detail-stage/actual-shared-page/native.out");
 const releaseDetails=await load("cx-index-sqlite-release-detail-stage/actual-release-detail/native.out");
 const query={snapshot:"S1",query:"fmt",provider:"",registry:"",name:"",sort:"relevance",limit:2,cursor:null};
 const a=await getPackages(async()=>response(packages.find(x=>x.state==="first-S1-package-page").value),query);assert.equal(a.kind,"packages");assert.equal(a.value.items.length,2);
 const next=nextPackageQuery(query,a.value);
 const b=await getPackages(async()=>response(packages.find(x=>x.state==="old-S1-page-after-publish-S2").value),next);assert.equal(b.kind,"packages");
 const item=b.value.items[0];assert.equal(item.coordinate.provider,"fixture-c");
 const detail=details.find(x=>x.value?.kind==="package-detail"&&x.value.snapshotId==="S1"&&x.value.item.packageId===item.packageId).value;
 const d=await getPackageDetail(async()=>response(detail),{snapshot:"S1",packageId:item.packageId});assert.equal(d.kind,"detail");assert.deepEqual(d.value.item,item);
 const releaseInput={snapshot:"S1",packageId:item.packageId,limit:2,cursor:null};
 const page=await getReleases(async()=>response(releases.find(x=>x.state==="S1-first").value),releaseInput);assert.equal(page.kind,"releases");
 const rest=await getReleases(async()=>response(releases.find(x=>x.state==="S1-rest").value),nextReleaseQuery(releaseInput,page.value));assert.equal(rest.kind,"releases");
 const target=page.value.items.find(x=>x.releaseId==="C-r1");
 const record=releaseDetails.find(x=>x.value?.kind==="release-detail"&&x.value.snapshotId==="S1"&&x.value.item.releaseId===target.releaseId).value;
 const r=await getReleaseDetail(async()=>response(record),{snapshot:"S1",packageId:item.packageId,releaseId:target.releaseId});assert.equal(r.kind,"release");assert.deepEqual(r.value.item,target);
 const encoded=releaseDetails.find(x=>x.value?.item?.releaseId==="C-variant/explicit%id").value;
 const e=await getReleaseDetail(async path=>{assert.match(path,/\/C-variant%2Fexplicit%25id\?/);return response(encoded);},{snapshot:"S1",packageId:item.packageId,releaseId:encoded.item.releaseId});assert.equal(e.kind,"release");
 console.log("Native JSON replay actual-current A (independent fixture); S1 page ids="+a.value.items.length+"+"+b.value.items.length+" -> "+item.packageId+" release C-r1 exact agreement, encoded="+e.value.item.releaseId+" release pages="+page.value.items.length+"+"+rest.value.items.length);
});
