import test from "node:test";
import assert from "node:assert/strict";
import {packageDetailPath,packageDetailLink,readPackageDetail,packageDetailContract,getPackageDetail} from "../current-api.mjs";
const input={snapshot:"snapshot S1",packageId:"opaque:fixture-a/local/fmt%2F?rev#1"};
const coverage={scopeBasis:"declared-sources-only",status:"partial",sources:[]};
const detail={format:"cx-catalog-http/1",kind:"package-detail",snapshotId:input.snapshot,coverage,warnings:[],item:{packageId:input.packageId,coordinate:{provider:"fixture-a",registry:"local",name:"fmt"},description:null,coverage:"partial"}};
const response=(value,status=200)=>({status,headers:{get:()=>"application/json"},json:async()=>value});
test("pinned detail link roundtrip and path encode opaque source identity exactly once",async()=>{
 const link=packageDetailLink(input);assert.deepEqual(readPackageDetail(link),input);
 let calls=[];const result=await getPackageDetail(async(route,options)=>{calls.push([route,options]);return response(detail);},input);
 assert.equal(result.kind,"detail");assert.equal(result.value.item.packageId,input.packageId);assert.equal(result.value.item.description,null);
 assert.equal(calls.length,1);assert.equal(calls[0][0],"/api/v1/packages/opaque%3Afixture-a%2Flocal%2Ffmt%252F%3Frev%231?snapshot=snapshot+S1");
 assert.equal(calls[0][1].method,"GET");assert.equal(calls[0][1].redirect,"error");
 console.log("Injected detail request="+calls.length+" exact pin="+input.snapshot+" exact opaque id="+result.value.item.packageId);
});
test("reject invalid route, dot segments, mismatching pin or same-name different identity",()=>{
 assert.equal(readPackageDetail("?mode=api&view=package&id=A"),null);
 assert.equal(packageDetailPath({...input,packageId:".."}),null);assert.equal(packageDetailPath({...input,packageId:"."}),null);
 assert.equal(packageDetailPath({...input,packageId:"a".repeat(513)}),null);
 assert.ok(packageDetailContract(detail,input));
 assert.equal(packageDetailContract({...detail,snapshotId:"S2"},input),false);
 assert.equal(packageDetailContract({...detail,item:{...detail.item,packageId:"opaque:fixture-b/local/fmt"}},input),false);
 assert.equal(packageDetailContract({...detail,item:{...detail.item,releases:[]}},input),false);
});
test("404/422/410/503 detail errors remain typed with no current or fixture fallback",async()=>{
 for(const status of [404,422,410,503]){let calls=0;const result=await getPackageDetail(async route=>{calls++;assert.equal(route,packageDetailPath(input));return response(detail,status);},input);assert.deepEqual(result,{kind:"error",reason:"status",status});assert.equal(calls,1);}
 console.log("Injected statuses=404,422,410,503 each calls=1");
});

test("actual source contract distinguishes missing snapshot and known absence sharing HTTP 404",async()=>{
 for(const [status,code] of [[404,"snapshot-not-found"],[404,"package-not-observed"],[422,"package-coverage-unknown"]]){
   const value={type:"urn:cx:problem:"+code,title:"Test",status,code,detail:"Injected source-schema example",snapshotId:input.snapshot};
   const result=await getPackageDetail(async()=>({...response(value,status),headers:{get:()=>"application/problem+json"}}),input);
   assert.equal(result.code,code);
   const mismatch=await getPackageDetail(async()=>({...response({...value,snapshotId:"other"},status),headers:{get:()=>"application/problem+json"}}),input);
   assert.equal(mismatch.code,undefined);
 }
 assert.equal(packageDetailPath({...input,packageId:"\u0000"}),null);
 assert.equal(packageDetailPath({...input,packageId:"é".repeat(257)}),null);
 console.log("Injected source-compatible problem codes: 404 snapshot-not-found, 404 package-not-observed, 422 package-coverage-unknown");
});
