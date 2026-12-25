import test from "node:test";
import assert from "node:assert/strict";
import fs from "node:fs/promises";
import {getCurrent} from "../current-api.mjs";
import {snapshotQuery,snapshotPageContract,nextSnapshotQuery,snapshotLink,getSnapshots} from "../snapshot-api.mjs";
const coverage={scopeBasis:"declared-sources-only",status:"partial",sources:[]};
const row=id=>({snapshotId:id,coverage,publishedAt:null});
const q={snapshot:"S3",limit:2,cursor:null};
const page={format:"cx-catalog-http/1",kind:"snapshot-page",snapshotId:"S3",coverage,warnings:[],items:[row("S3"),row("S2")],pagination:{limit:2,nextCursor:"opaque"}};
const response=(v,status=200)=>({status,headers:{get:()=>"application/json"},json:async()=>v});
test("pin parent chain, opaque cursor, exact selected snapshot and no version ordering",async()=>{
 const a=await getSnapshots(async path=>{assert.equal(path,"/api/v1/snapshots?snapshot=S3&limit=2");return response(page);},q);
 assert.equal(a.kind,"snapshots");assert.deepEqual(a.value.items.map(x=>x.snapshotId),["S3","S2"]);
 const n=nextSnapshotQuery(q,a.value);assert.deepEqual(n,{...q,cursor:"opaque"});assert.equal(snapshotLink("S2"),"?mode=api&snapshot=S2");
 assert.equal(snapshotPageContract({...page,items:[row("S2"),row("S3")]},q),false);
 assert.equal(snapshotPageContract({...page,items:[row("S3"),row("S3")]},q),false);
 assert.equal(snapshotQuery({...q,snapshot:""}),null);
 for(const status of [400,404,409,503]){let calls=0;const result=await getSnapshots(async path=>{calls++;assert.equal(path,snapshotQuery(q));return response(page,status);},q);assert.deepEqual(result,{kind:"error",reason:"status",status});assert.equal(calls,1);}
});
const path=process.env.CX_INDEX_SNAPSHOT_NATIVE_JSONL;
test("actual native snapshot JSONL replay S3 parent chain then explicit S2 pin, current agrees",{skip:!path},async()=>{
 const text=await fs.readFile(path,"utf8"),records=text.trim().split("\n").map(s=>JSON.parse(s)),find=state=>records.find(r=>r.state===state).value;
 const c=await getCurrent(async()=>response(find("current-agreement")));assert.equal(c.kind,"current");assert.equal(c.value.snapshotId,"S3");
 const a=await getSnapshots(async()=>response(find("S3-first")),q);assert.equal(a.kind,"snapshots");assert.deepEqual(a.value.items[0],c.value.item);
 const b=await getSnapshots(async()=>response(find("S3-rest")),nextSnapshotQuery(q,a.value));assert.equal(b.kind,"snapshots");
 assert.deepEqual(a.value.items.concat(b.value.items).map(x=>x.snapshotId),["S3","S2","S1"]);
 const selected=await getSnapshots(async()=>response(find("S2-pinned")),{snapshot:"S2",limit:25,cursor:null});assert.equal(selected.kind,"snapshots");assert.deepEqual(selected.value.items.map(x=>x.snapshotId),["S2","S1"]);
 const controls=find("status-controls");assert.equal(controls["foreign-channel"],404);assert.equal(controls["unpublished-ready"],404);
 console.log("Native snapshot replay current=S3, pinned S3 pages 2+1 S3→S2→S1, explicit S2→S1, foreign/ready absent statuses=404");
});

test("explicit pin uses snapshot route only; invalid or unavailable pin never resolves current",async()=>{
 const {getSnapshotSelection}=await import("../snapshot-api.mjs");let calls=0;
 const selection=await getSnapshotSelection(async path=>{calls++;assert.equal(path,"/api/v1/snapshots?snapshot=S2&limit=25");return response({...page,snapshotId:"S2",items:[row("S2"),row("S1")],pagination:{limit:25,nextCursor:null}});},"?mode=api&snapshot=S2");
 assert.equal(selection.kind,"selection");assert.equal(selection.value.snapshotId,"S2");assert.equal(calls,1);
 const failed=await getSnapshotSelection(async path=>{calls++;assert.equal(path,"/api/v1/snapshots?snapshot=S2&limit=25");return response({},404);},"?mode=api&snapshot=S2");assert.equal(failed.status,404);assert.equal(calls,2);
 const invalid=await getSnapshotSelection(async()=>{calls++;return response({});},"?mode=api&snapshot=");assert.equal(invalid.reason,"query");assert.equal(calls,2);
});
