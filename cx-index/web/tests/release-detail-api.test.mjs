import test from "node:test";
import assert from "node:assert/strict";
import {releaseDetailPath,releaseDetailLink,readReleaseDetail,releaseDetailContract,getReleaseDetail} from "../current-api.mjs";
const input={snapshot:"S1",packageId:"fixture%2Fc",releaseId:"C-variant/explicit%id"};
const coverage={scopeBasis:"declared-sources-only",status:"partial",sources:[]};
const value={format:"cx-catalog-http/1",kind:"release-detail",snapshotId:"S1",coverage,warnings:[],item:{releaseId:input.releaseId,packageId:input.packageId,coordinate:{provider:"fixture-c",registry:"local",name:"fmt",version:"1.0",revision:null,versionScheme:null,variant:{abi:"abi-two"}},capability:{kind:"metadata-only",metadataOnly:true,consumptionAllowed:false},availability:"observed",yanked:null,provenance:[{sourceId:"source-c",checkpoint:null,publicLocator:null}]}};
test("raw release ID path preserves exact source and pin",async()=>{
 assert.deepEqual(readReleaseDetail(releaseDetailLink(input)),input);
 let calls=0;const result=await getReleaseDetail(async path=>{calls++;assert.equal(path,"/api/v1/releases/C-variant%2Fexplicit%25id?snapshot=S1");return {status:200,headers:{get:()=>"application/json"},json:async()=>value};},input);
 assert.equal(result.kind,"release");assert.equal(result.value.item.releaseId,input.releaseId);assert.equal(calls,1);
 assert.equal(releaseDetailContract({...value,item:{...value.item,packageId:"other"}},input),false);assert.equal(releaseDetailContract({...value,item:{...value.item,releaseId:"other"}},input),false);
 assert.equal(releaseDetailContract({...value,snapshotId:"S2"},input),false);
 assert.equal(releaseDetailPath({...input,releaseId:".."}),null);
 console.log("Injected release detail call="+calls+" raw="+result.value.item.releaseId);
});
test("release detail problem source statuses are distinct and pin checked",async()=>{
 for(const [status,code] of [[404,"release-not-observed"],[422,"release-coverage-unknown"],[404,"snapshot-not-found"]]){
   let calls=0;const result=await getReleaseDetail(async path=>{calls++;assert.equal(path,releaseDetailPath(input));return {status,headers:{get:()=>"application/problem+json"},json:async()=>({type:"urn:cx:problem:"+code,title:"Example",status,code,detail:"Injected example",snapshotId:"S1"})};},input);
   assert.equal(result.code,code);assert.equal(calls,1);
 }
});
