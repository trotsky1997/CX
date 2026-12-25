import test from "node:test";
import assert from "node:assert/strict";
import {modeOf,currentContract,getCurrent} from "../current-api.mjs";
const coverage={scopeBasis:"declared-sources-only",status:"partial",sources:[{sourceId:"source-a",provider:"fixture-provider",registry:"local",current:"partial",history:"unknown",target:"blocked",requestedScope:null,actualScope:"fixture",observedRecordCount:0}]};
const value={format:"cx-catalog-http/1",kind:"current-snapshot",snapshotId:"injected-S1",coverage,warnings:[{code:"partial",message:"test fixture"}],item:{snapshotId:"injected-S1",coverage:structuredClone(coverage),publishedAt:null}};
const response=(body,status=200,media="application/json")=>({status,headers:{get:k=>k==="content-type"?media:null},json:async()=>body});
test("explicit mode and strict injected contract preserve partial/unknown/zero and exact identity",async()=>{
 assert.equal(modeOf(""),"fixture");assert.equal(modeOf("?mode=api"),"api");assert.equal(modeOf("?mode=unknown"),"invalid");
 const calls=[];const result=await getCurrent(async(...args)=>{calls.push(args);return response(value);});
 assert.equal(result.kind,"current");assert.equal(result.value.snapshotId,"injected-S1");assert.deepEqual(result.value.coverage.sources[0],coverage.sources[0]);
 assert.equal(calls.length,1);assert.equal(calls[0][0],"/api/v1/snapshots/current");
 assert.equal(calls[0][1].method,"GET");assert.equal(calls[0][1].redirect,"error");assert.equal(calls[0][1].credentials,"same-origin");
 console.log("Injected transport calls="+calls.length+" snapshot="+result.value.snapshotId+" coverage="+result.value.coverage.status+" records="+result.value.coverage.sources[0].observedRecordCount);
});
test("contract rejects mismatched nested identity/coverage, invalid status, omitted keys and duplicate IDs",()=>{
 assert.ok(currentContract(value));
 for(const mutate of [v=>v.item.snapshotId="other",v=>v.item.coverage.sources[0].observedRecordCount=2,v=>v.coverage.status="full",v=>delete v.coverage.sources[0].history,v=>v.coverage.sources.push(v.coverage.sources[0]),v=>v.item.extra=true]){const copy=structuredClone(value);mutate(copy);assert.equal(currentContract(copy),false);}
});
test("injected failed status, media, malformed JSON and cancellation never fallback",async()=>{
 const seen=[];
 for(const status of [304,404,410,503]){const result=await getCurrent(async()=>response(value,status));assert.deepEqual(result,{kind:"error",reason:"status",status});seen.push(status);}
 assert.equal((await getCurrent(async()=>response(value,200,"text/html"))).reason,"media");
 assert.equal((await getCurrent(async()=>({...response(value),json:async()=>{throw Error("parse");}}))).reason,"json");
 assert.equal((await getCurrent(async()=>response({}))).reason,"contract");
 const abort=new AbortController();abort.abort();
 assert.equal((await getCurrent(async()=>{throw Error("cancelled");},{signal:abort.signal})).reason,"cancelled");
 console.log("Injected error statuses="+seen.join(",")+" no fallback");
});
