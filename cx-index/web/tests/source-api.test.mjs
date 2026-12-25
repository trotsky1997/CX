import test from "node:test";
import assert from "node:assert/strict";
import fs from "node:fs/promises";
import {sourceQuery,sourcePageContract,nextSourceQuery,sourceDetailPath,sourceDetailLink,readSourceDetail,sourceDetailContract,getSources,getSourceDetail} from "../current-api.mjs";
const cov={sourceId:"scope:fixture%2Fblocked",provider:"fixture-c",registry:"local",current:"blocked",history:"unknown",target:"unknown",requestedScope:"target-a",actualScope:null,observedRecordCount:null};
const row={coverage:cov,provenance:{sourceId:cov.sourceId,checkpoint:"blocked-1",publicLocator:null}};
const coverage={scopeBasis:"declared-sources-only",status:"partial",sources:[cov]};
const q={snapshot:"S1",limit:1,cursor:null};
const page={format:"cx-catalog-http/1",kind:"source-page",snapshotId:"S1",coverage,warnings:[],items:[row],pagination:{limit:1,nextCursor:"opaque"}};
const detail={format:page.format,kind:"source-detail",snapshotId:"S1",coverage,warnings:[],item:row};
const response=(v,status=200,media="application/json")=>({status,headers:{get:()=>media},json:async()=>v});
test("injected source page/detail keep blocked/null, exact scope and checkpoint",async()=>{
 const a=await getSources(async path=>{assert.equal(path,"/api/v1/sources?snapshot=S1&limit=1");return response(page);},q);assert.equal(a.kind,"sources");assert.equal(a.value.items[0].coverage.current,"blocked");assert.equal(a.value.items[0].coverage.observedRecordCount,null);
 assert.deepEqual(nextSourceQuery(q,a.value),{...q,cursor:"opaque"});
 const input={snapshot:"S1",sourceId:cov.sourceId};assert.deepEqual(readSourceDetail(sourceDetailLink(input)),input);
 const d=await getSourceDetail(async path=>{assert.equal(path,"/api/v1/sources/scope%3Afixture%252Fblocked?snapshot=S1");return response(detail);},input);assert.equal(d.kind,"source");assert.equal(d.value.item.provenance.checkpoint,"blocked-1");
 assert.equal(sourceDetailContract({...detail,item:{...row,provenance:{...row.provenance,sourceId:"other"}}},input),false);
 assert.equal(sourcePageContract({...page,items:[{...row,coverage:{...cov,current:"complete"}}]},q),false);
 assert.equal(sourceQuery({...q,limit:101}),null);assert.equal(sourceDetailPath({...input,sourceId:".."}),null);
});
test("source detail missing scope vs missing snapshot typed and no fallback",async()=>{
 for(const code of ["source-not-declared","snapshot-not-found"]){let calls=0;const d=await getSourceDetail(async path=>{calls++;assert.equal(path,sourceDetailPath({snapshot:"S1",sourceId:cov.sourceId}));return response({type:"urn:cx:problem:"+code,title:"Example",status:404,code,detail:"example",snapshotId:"S1"},404,"application/problem+json");},{snapshot:"S1",sourceId:cov.sourceId});assert.equal(d.code,code);assert.equal(calls,1);}
});
const root=process.env.CX_INDEX_NATIVE_EVIDENCE_ROOT;
test("actual native source JSONL replay two pages and distinct blocked retained scope",{skip:!root},async()=>{
 const text=await fs.readFile(root+"/cx-index-sqlite-source-stage/actual-source/native.out","utf8");
 const records=text.trim().split("\n").map(s=>JSON.parse(s)),find=state=>records.find(r=>r.state===state).value;
 const input={snapshot:"S1",limit:2,cursor:null};
 const a=await getSources(async()=>response(find("S1-first")),input);assert.equal(a.kind,"sources");
 const b=await getSources(async()=>response(find("S1-rest")),nextSourceQuery(input,a.value));assert.equal(b.kind,"sources");
 const blocked=b.value.items.find(i=>i.coverage.current==="blocked"),active=b.value.items.find(i=>i.coverage.current!=="blocked");
 assert.equal(blocked.coverage.provider,active.coverage.provider);assert.notEqual(blocked.coverage.sourceId,active.coverage.sourceId);
 const d=records.find(r=>r.state==="S1-exact-detail"&&r.value.item.coverage.sourceId===blocked.coverage.sourceId).value;
 const exact=await getSourceDetail(async()=>response(d),{snapshot:"S1",sourceId:blocked.coverage.sourceId});assert.deepEqual(exact.value.item,blocked);
 const retained=records.find(r=>r.state==="S2-exact-retained-or-updated"&&r.value.item.coverage.sourceId===blocked.coverage.sourceId).value;
 const d2=await getSourceDetail(async()=>response(retained),{snapshot:"S2",sourceId:blocked.coverage.sourceId});assert.deepEqual(d2.value.item,blocked);
 const latest=await getSources(async()=>response(find("S2-current")),{snapshot:"S2",limit:25,cursor:null});assert.equal(latest.kind,"sources");assert.equal(latest.value.items.length,5);
 console.log("Native source replay S1="+a.value.items.length+"+"+b.value.items.length+" S2="+latest.value.items.length+" independent blocked="+blocked.coverage.sourceId+" retained="+blocked.provenance.checkpoint);
});
