import test from "node:test";
import assert from "node:assert/strict";
import fs from "node:fs/promises";
import {dependencyQuery,dependencyPageContract,nextDependencyQuery,getDependencies} from "../current-api.mjs";
const input={snapshot:"S1",packageId:"fixture-c",releaseId:"C-r1",limit:2,cursor:null,role:""};
const coverage={scopeBasis:"declared-sources-only",status:"partial",sources:[]};
const row={ownerReleaseId:"C-r1",recordId:"edge",name:"fmt",provider:"fixture-b",registry:"local",role:"host",versionExpression:">= 1",condition:"linux",unresolved:null,raw:{groupKind:"any",sourceId:"source",checkpoint:"r1",sourceTargetState:"explicit-coordinate"},consumptionAllowed:false};
const page={format:"cx-catalog-http/1",kind:"dependency-page",snapshotId:"S1",coverage,warnings:[{code:"dependency-coverage-unknown",message:"Test"}],items:[row],pagination:{limit:2,nextCursor:"opaque cursor"}};
const response=(v,status=200)=>({status,headers:{get:()=>"application/json"},json:async()=>v});
test("injected direct observations keep owner/pin/role and unresolved semantics",async()=>{
 const filtered={...input,role:"host"};let calls=0;
 const result=await getDependencies(async path=>{calls++;assert.match(path,/\/releases\/C-r1\/dependencies\?snapshot=S1&limit=2&role=host$/);return response(page);},filtered);
 assert.equal(result.kind,"dependencies");assert.equal(result.value.items[0].unresolved,null);assert.equal(result.value.items[0].consumptionAllowed,false);
 assert.deepEqual(nextDependencyQuery(filtered,result.value),{...filtered,cursor:"opaque cursor"});
 for(const mutate of [v=>v.items[0].ownerReleaseId="other",v=>v.items[0].consumptionAllowed=true,v=>v.items[0].unresolved="false",v=>v.snapshotId="S2"]){const copy=structuredClone(page);mutate(copy);assert.equal(dependencyPageContract(copy,input),false);}
 assert.equal(dependencyQuery({...input,role:"resolved"}),null);
 console.log("Injected direct calls="+calls+" owner=C-r1 role=host unresolved=unknown");
});
test("injected errors stay in selected release without fallback",async()=>{
 for(const status of [400,409,422,404,503]){let count=0;const r=await getDependencies(async path=>{count++;assert.equal(path,dependencyQuery(input));return response(page,status);},input);assert.deepEqual(r,{kind:"error",reason:"status",status});assert.equal(count,1);}
});
const root=process.env.CX_INDEX_NATIVE_EVIDENCE_ROOT;
test("actual native direct dependency JSONL replay: group facts, filtered rows, empty unknown",{skip:!root},async()=>{
 const text=await fs.readFile(root+"/cx-index-sqlite-dependency-stage/actual-dependency/native.out","utf8");
 const records=text.trim().split("\n").map(s=>JSON.parse(s));
 const find=state=>records.find(r=>r.state===state).value;
 const p=await getDependencies(async()=>response(find("S1-first")),input);assert.equal(p.kind,"dependencies");assert.equal(p.value.items.length,2);assert.equal(p.value.items[0].raw.groupKind,"any");assert.equal(p.value.items[0].unresolved,null);
 const n=await getDependencies(async()=>response(find("S1-rest")),nextDependencyQuery(input,p.value));assert.equal(n.kind,"dependencies");assert.equal(n.value.items[0].role,"run");assert.equal(n.value.items[0].unresolved,true);
 const f=await getDependencies(async()=>response(find("S1-host-filter")),{...input,role:"host",limit:25});assert.equal(f.kind,"dependencies");assert.deepEqual(f.value.items,p.value.items);
 const e=await getDependencies(async()=>response(find("S2-empty-unknown")),{...input,snapshot:"S2",releaseId:"C-r2",limit:25});assert.equal(e.kind,"dependencies");assert.equal(e.value.items.length,0);assert.equal(e.value.warnings[0].code,"dependency-coverage-unknown");
 console.log("Native JSON replay S1 rows="+p.value.items.length+"+"+n.value.items.length+" host="+f.value.items.length+" group="+p.value.items[0].raw.groupKind+" S2 empty="+e.value.items.length+" warning="+e.value.warnings[0].code);
});
