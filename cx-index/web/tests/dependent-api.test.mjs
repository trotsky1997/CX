import test from "node:test";
import assert from "node:assert/strict";
import fs from "node:fs/promises";
import {dependentQuery,dependentPageContract,nextDependentQuery,getDependents} from "../current-api.mjs";
const input={snapshot:"S1",packageId:"fixture-b%2Ffmt",limit:1,cursor:null,role:""};
const coverage={scopeBasis:"declared-sources-only",status:"partial",sources:[]};
const row={ownerReleaseId:"A-r1",recordId:"edge",name:"fmt",provider:"fixture-b",registry:"local",role:"run",versionExpression:null,condition:null,unresolved:null,raw:{sourceTargetState:"explicit-coordinate",sourceTargetPackageId:input.packageId,sourceId:"source-a"},consumptionAllowed:false};
const page={format:"cx-catalog-http/1",kind:"dependent-page",snapshotId:"S1",coverage,warnings:[{code:"dependency-coverage-unknown",message:"test"}],items:[row],pagination:{limit:1,nextCursor:"opaque cb1"}};
const response=(v,status=200)=>({status,headers:{get:()=>"application/json"},json:async()=>v});
test("explicit source target binding and owner identity are distinct, cursor remains pinned",async()=>{
 const result=await getDependents(async path=>{assert.equal(path,"/api/v1/packages/fixture-b%252Ffmt/dependents?snapshot=S1&limit=1");return response(page);},input);
 assert.equal(result.kind,"dependents");assert.notEqual(result.value.items[0].ownerReleaseId,input.packageId);assert.equal(result.value.items[0].raw.sourceTargetPackageId,input.packageId);
 assert.deepEqual(nextDependentQuery(input,result.value),{...input,cursor:"opaque cb1"});
 for(const mutate of [v=>v.items[0].raw.sourceTargetPackageId="other-fmt",v=>v.items[0].raw.sourceTargetState="unresolved",v=>v.items[0].ownerReleaseId=null,v=>v.items[0].consumptionAllowed=true,v=>v.snapshotId="S2",v=>v.kind="dependency-page"]){const copy=structuredClone(page);mutate(copy);assert.equal(dependentPageContract(copy,input),false);}
 assert.equal(dependentQuery({...input,role:"possible"}),null);
 console.log("Injected explicit target distinct owner; exact opaque pin preserved");
});
test("injected 400/409/422/404/503 never fallback",async()=>{
 for(const status of [400,409,422,404,503]){let calls=0;const result=await getDependents(async path=>{calls++;assert.equal(path,dependentQuery(input));return response(page,status);},input);assert.deepEqual(result,{kind:"error",reason:"status",status});assert.equal(calls,1);}
});
const root=process.env.CX_INDEX_NATIVE_EVIDENCE_ROOT;
test("actual reverse native JSONL replay exact owner A-r1 then C-r1; same-name distinct empty",{skip:!root},async()=>{
 const text=await fs.readFile(root+"/cx-index-sqlite-dependents-stage/actual-dependent/native.out","utf8");
 const rows=text.trim().split("\n").map(s=>JSON.parse(s));const find=state=>rows.find(r=>r.state===state).value;
 const first=find("S1-first"),target=first.items[0].raw.sourceTargetPackageId;
 const i={...input,packageId:target};
 const a=await getDependents(async()=>response(first),i);assert.equal(a.kind,"dependents");assert.equal(a.value.items[0].ownerReleaseId,"A-r1");assert.equal(a.value.items[0].unresolved,null);
 const b=await getDependents(async()=>response(find("S1-rest")),nextDependentQuery(i,a.value));assert.equal(b.kind,"dependents");assert.equal(b.value.items[0].ownerReleaseId,"C-r1");
 const h=await getDependents(async()=>response(find("S1-host")),{...i,role:"host",limit:25});assert.deepEqual(h.value.items,b.value.items);
 const pkgText=await fs.readFile(root+"/cx-index-sqlite-app-stage/actual-packages/native.out","utf8");
 const packageRows=pkgText.trim().split("\n").map(s=>JSON.parse(s)).find(r=>r.state==="old-S1-page-after-publish-S2").value.items;
 const other=packageRows.find(r=>r.coordinate.provider==="fixture-c").packageId;assert.notEqual(other,target);
 const e=await getDependents(async()=>response(find("S2-same-name-distinct-empty")),{...i,snapshot:"S2",packageId:other,limit:25});assert.equal(e.kind,"dependents");assert.equal(e.value.items.length,0);assert.equal(e.value.warnings[0].code,"dependency-coverage-unknown");
 console.log("Native reverse replay target="+target+" owners="+a.value.items[0].ownerReleaseId+","+b.value.items[0].ownerReleaseId+" host="+h.value.items.length+" distinct S2="+e.value.items.length+" warning="+e.value.warnings[0].code);
});
