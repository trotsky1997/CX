import test from "node:test";
import assert from "node:assert/strict";
import {releaseQuery,releasePageContract,nextReleaseQuery,getReleases} from "../current-api.mjs";
const input={snapshot:"S1",packageId:"fixture%2Fc/local/fmt",limit:2,cursor:null};
const coverage={scopeBasis:"declared-sources-only",status:"partial",sources:[]};
const row=(id,version,revision,variant)=>({releaseId:id,packageId:input.packageId,coordinate:{provider:"fixture-c",registry:"local",name:"fmt",version,versionScheme:null,revision,variant},capability:{kind:"metadata-only",metadataOnly:true,consumptionAllowed:false},availability:"observed",yanked:null,provenance:[{sourceId:"source-c",checkpoint:null,publicLocator:null}]});
const page={format:"cx-catalog-http/1",kind:"release-page",snapshotId:"S1",coverage,warnings:[],items:[row("C-r0-unknown","10.0",null,{}),row("C-r1","2.0","r1",{abi:"abi-one"})],pagination:{limit:2,nextCursor:"opaque+/?="}};
const response=(value,status=200)=>({status,headers:{get:()=>"application/json"},json:async()=>value});
test("actual route-shaped injected pages preserve stable response order, variant, null and pinned ID",async()=>{
 const calls=[];const transport=async(path,opts)=>{calls.push([path,opts]);return response(calls.length===1?page:{...page,items:[row("C-r1-variant","2.0","r1",{abi:"abi-two"})],pagination:{limit:2,nextCursor:null}});};
 const a=await getReleases(transport,input);assert.equal(a.kind,"releases");assert.deepEqual(a.value.items.map(x=>x.releaseId),["C-r0-unknown","C-r1"]);assert.equal(a.value.items[0].coordinate.revision,null);assert.equal(a.value.items[0].yanked,null);
 const next=nextReleaseQuery(input,a.value);assert.deepEqual(next,{...input,cursor:page.pagination.nextCursor});
 const b=await getReleases(transport,next);assert.equal(b.value.items[0].coordinate.variant.abi,"abi-two");assert.equal(nextReleaseQuery(next,b.value),null);
 assert.equal(calls[0][0],"/api/v1/packages/fixture%252Fc%2Flocal%2Ffmt/versions?snapshot=S1&limit=2");
 assert.equal(new URL(calls[1][0],"https://example.invalid").searchParams.get("cursor"),"opaque+/?=");
 console.log("Injected release pages: "+a.value.items.map(x=>x.releaseId).join(",")+" -> "+b.value.items[0].releaseId+" pin=S1 calls="+calls.length);
});
test("contract rejects wrong package/snapshot, duplicate releases, invalid capability and cursor; unsupported sort rejected",()=>{
 assert.ok(releasePageContract(page,input));
 for(const change of [v=>v.snapshotId="S2",v=>v.items[0].packageId="other",v=>v.items[1].releaseId=v.items[0].releaseId,v=>v.items[0].capability.consumptionAllowed=true,v=>v.items[0].coordinate.variant=null,v=>v.pagination.limit=1]){const copy=structuredClone(page);change(copy);assert.equal(releasePageContract(copy,input),false);}
 assert.equal(releasePageContract(page,{...input,cursor:page.pagination.nextCursor}),false);assert.equal(releaseQuery({...input,sort:"newest"}),null);
});
test("injected statuses never substitute current, change pin or show fixture data",async()=>{
 for(const status of [400,409,422,404,503]){let calls=0;const result=await getReleases(async path=>{calls++;assert.equal(path,releaseQuery(input));return response(page,status);},input);assert.deepEqual(result,{kind:"error",reason:"status",status});assert.equal(calls,1);}
 console.log("Injected release failures=400,409,422,404,503 one request each");
});
