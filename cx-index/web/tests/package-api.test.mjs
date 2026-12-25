import test from "node:test";
import assert from "node:assert/strict";
import {packageQuery,packageContract,nextPackageQuery,getPackages} from "../current-api.mjs";
const input=Object.freeze({snapshot:"S1",query:"fmt & literal",provider:"",registry:"",name:"",sort:"relevance",limit:2,cursor:null});
const coverage={scopeBasis:"declared-sources-only",status:"partial",sources:[]};
const item=(id,provider)=>({packageId:id,coordinate:{provider,registry:"local",name:"fmt"},description:null,coverage:"partial"});
const page={format:"cx-catalog-http/1",kind:"package-page",snapshotId:"S1",coverage,warnings:[],items:[item("A","fixture-a"),item("B","fixture-b")],pagination:{limit:2,nextCursor:"opaque+/?="}};
const response=(value,status=200)=>({status,headers:{get:()=>"application/json"},json:async()=>value});
test("injected two pages preserve exact pinned snapshot and opaque cursor plus literal query",async()=>{
 const calls=[];
 const transport=async(route,options)=>{calls.push([route,options]);return response(calls.length===1?page:{...page,items:[item("C","fixture-c")],pagination:{limit:2,nextCursor:null}});};
 const a=await getPackages(transport,input);assert.equal(a.kind,"packages");assert.equal(a.value.items.length,2);assert.notEqual(a.value.items[0].packageId,a.value.items[1].packageId);
 const next=nextPackageQuery(input,a.value);assert.equal(next.snapshot,"S1");assert.equal(next.cursor,page.pagination.nextCursor);assert.equal(next.query,input.query);
 const b=await getPackages(transport,next);assert.equal(b.kind,"packages");assert.equal(nextPackageQuery(next,b.value),null);
 const paths=calls.map(c=>new URL(c[0],"https://example.invalid"));
 assert.equal(paths[0].searchParams.get("query"),input.query);assert.equal(paths[1].searchParams.get("cursor"),page.pagination.nextCursor);
 assert.ok(paths.every(p=>p.pathname==="/api/v1/packages"&&p.searchParams.get("snapshot")==="S1"));assert.equal(calls[0][1].method,"GET");
 console.log("Injected calls="+calls.length+" page1="+a.value.items.map(x=>x.packageId).join(",")+" page2="+b.value.items.map(x=>x.packageId).join(",")+" pin=S1");
});
test("strict package contract rejects wrong snapshot, duplicates, oversize, cursor and unsupported query",async()=>{
 assert.ok(packageContract(page,input));assert.equal(packageQuery({...input,target:"linux"}),null);
 for(const change of [v=>v.snapshotId="S2",v=>v.items.push(item("C","fixture-c")),v=>v.items[1].packageId="A",v=>v.pagination.limit=3,v=>v.pagination.nextCursor=""]){const c=structuredClone(page);change(c);assert.equal(packageContract(c,input),false);}
 assert.equal(packageContract(page,{...input,cursor:page.pagination.nextCursor}),false);
 let calls=0;let result=await getPackages(async()=>{calls++;return response(page);},{...input,snapshot:""});assert.equal(result.reason,"query");assert.equal(calls,0);
});
test("injected reader errors never request current or fixture fallback",async()=>{
 for(const status of [400,409,410,422,503]){let count=0;const result=await getPackages(async route=>{count++;assert.ok(route.startsWith("/api/v1/packages?"));return response(page,status);},input);assert.deepEqual(result,{kind:"error",reason:"status",status});assert.equal(count,1);}
 console.log("Injected typed errors=400,409,410,422,503 requests=one per failure");
});
