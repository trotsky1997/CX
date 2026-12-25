import test from "node:test";import assert from "node:assert/strict";import http from "node:http";
import {once} from "node:events";import {searchLink,readSearchLink} from "../search-link.mjs";
import {getPackages,nextPackageQuery} from "../current-api.mjs";
test("real loopback requests replay pinned first and next page URLs",async()=>{
 const seen=[],token="opaque /+&??"; const s=http.createServer((req,res)=>{
  const u=new URL(req.url,"http://localhost");seen.push(u);
  res.setHeader("Content-Type","application/json");
  res.end(JSON.stringify({format:"cx-catalog-http/1",kind:"package-page",snapshotId:"S1",coverage:{scopeBasis:"declared-sources-only",status:"partial",sources:[]},warnings:[],items:[],pagination:{limit:1,nextCursor:u.searchParams.has("cursor")?null:token}}));
 });
 s.listen(0,"127.0.0.1");await once(s,"listening");
 try{const get=(route,opts)=>fetch("http://127.0.0.1:"+s.address().port+route,opts);
 const first={snapshot:"S1",query:"c++ & toolbox",provider:"",registry:"local",name:"",sort:"name",limit:1,cursor:null};
 const firstURL=searchLink(first);const a=await getPackages(get,readSearchLink(firstURL));assert.equal(a.kind,"packages");
 const nextURL=searchLink(nextPackageQuery(first,a.value));assert.equal((await getPackages(get,readSearchLink(nextURL))).kind,"packages");
 assert.equal((await getPackages(get,readSearchLink(firstURL))).kind,"packages");
 assert.deepEqual(seen.map(u=>u.searchParams.get("cursor")),[null,token,null]);
 assert.ok(seen.every(u=>u.pathname==="/api/v1/packages"&&u.searchParams.get("query")===first.query&&u.searchParams.get("snapshot")==="S1"));
 }finally{s.closeAllConnections();await new Promise(resolve=>s.close(resolve));}
});
