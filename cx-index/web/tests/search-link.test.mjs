import test from "node:test";
import assert from "node:assert/strict";
import {searchLink,readSearchLink} from "../search-link.mjs";
const q={snapshot:"S1",query:"c++ & 空",provider:"",registry:"local",name:"",sort:"provider",limit:2,cursor:"opaque+?&/%="};
test("round trip opaque page token, literal query and exact filters",()=>{
 assert.deepEqual(readSearchLink(searchLink(q)),q);
 assert.deepEqual(readSearchLink(searchLink({...q,cursor:null})),{...q,cursor:null});
});
test("invalid pins and ambiguous filters do not downgrade to current",()=>{
 for(const search of ["?mode=api&view=search",searchLink(q)+"&limit=8",searchLink(q)+"&extra=x",searchLink(q).replace("limit=2","limit=02"),searchLink(q)+"&snapshot=S2",searchLink(q).replace("sort=provider","sort=nope"),searchLink(q).replace("snapshot=S1","snapshot=%00")])assert.equal(readSearchLink(search),null);
});
