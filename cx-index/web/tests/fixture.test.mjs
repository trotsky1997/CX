import test from "node:test";
import assert from "node:assert/strict";
import {catalog} from "../fixture.mjs";
import {defaultState,readState,toSearch,query,coordinate} from "../model.mjs";
test("same-name provider-qualified records remain distinct",()=>{
 const result=query(readState("?q=fmt&view=results&snapshot=fixture-local-01"));
 assert.equal(result.kind,"results");assert.equal(result.coverage,"partial");
 assert.deepEqual(result.items.map(x=>x.provider),["conan","vcpkg"]);
 assert.equal(new Set(result.items.map(x=>x.id)).size,2);assert.equal(new Set(result.items.map(coordinate)).size,2);
});
test("filters preserve explicit unknown and source-qualified variants",()=>{
 assert.equal(query({...defaultState,q:"fmt",provider:"vcpkg"}).items[0].revision,"1");
 assert.equal(query({...defaultState,q:"fmt",target:"unknown"}).items[0].provider,"conan");
 assert.equal(query({...defaultState,q:"fmt",target:"linux-x64"}).items[0].provider,"vcpkg");
 assert.equal(query({...defaultState,capability:"withdrawn"}).items[0].status,"withdrawn");
});
test("empty differs from invalid and retired snapshot, no implicit snapshot switching",()=>{
 assert.equal(query({...defaultState,q:"no such record"}).kind,"empty");
 for(const [field,value] of [["snapshot","retired-fixture"],["provider","unknown"],["capability","false"],["sort","bad"],["target","unsupported"],["q","x".repeat(201)]]){
   const result=query({...defaultState,[field]:value});assert.equal(result.kind,"error");assert.equal(result.field,field);assert.equal(result.items.length,0);
 }
});
test("query links roundtrip explicit snapshot, facets and order",()=>{
 const state={...defaultState,q:"fmt C++",provider:"vcpkg",target:"linux-x64",capability:"metadata-only",sort:"observed",view:"results"};
 const url=toSearch(state);assert.match(url,/snapshot=fixture-local-01/);assert.deepEqual(readState(url),state);assert.equal(catalog.packages.length,5);
});
