import {currentContract,getCurrent} from "./current-api.mjs";
const object=v=>v!==null&&typeof v==="object"&&!Array.isArray(v);
const shape=(v,keys)=>object(v)&&Object.keys(v).length===keys.length&&keys.every(k=>Object.hasOwn(v,k));
const str=(v,max)=>typeof v==="string"&&v.length>0&&new TextEncoder().encode(v).length<=max&&!/[\x00-\x1f\x7f]/.test(v);
const warning=w=>shape(w,["code","message"])&&typeof w.code==="string"&&w.code.length>0&&w.code.length<=64&&typeof w.message==="string"&&w.message.length>0&&w.message.length<=1024;
// Reuse existing CurrentSnapshot validator for its exactly matching nested
// Snapshot and Coverage schema. This is validation only, not a response.
const snapshotRow=row=>object(row)&&currentContract({format:"cx-catalog-http/1",kind:"current-snapshot",snapshotId:row.snapshotId,coverage:row.coverage,warnings:[],item:row});
const covEqual=(a,b)=>a.status===b.status&&a.scopeBasis===b.scopeBasis&&a.sources.length===b.sources.length&&a.sources.every(s=>{const t=b.sources.find(x=>x.sourceId===s.sourceId);return !!t&&Object.keys(s).every(k=>Object.is(s[k],t[k]));});
export function snapshotQuery(input){
 if(!shape(input,["snapshot","limit","cursor"])||!str(input.snapshot,64)||!Number.isInteger(input.limit)||input.limit<1||input.limit>100||!(input.cursor===null||str(input.cursor,2048)))return null;
 const p=new URLSearchParams({snapshot:input.snapshot,limit:String(input.limit)});if(input.cursor!==null)p.set("cursor",input.cursor);
 return "/api/v1/snapshots?"+p.toString();
}
export function snapshotPageContract(v,input){
 if(!shape(v,["format","kind","snapshotId","coverage","warnings","items","pagination"])||v.format!=="cx-catalog-http/1"||v.kind!=="snapshot-page"||v.snapshotId!==input.snapshot||!snapshotRow({snapshotId:v.snapshotId,coverage:v.coverage,publishedAt:null})||!Array.isArray(v.warnings)||v.warnings.length>100||!v.warnings.every(warning)||!Array.isArray(v.items)||v.items.length>input.limit||!v.items.every(snapshotRow)||new Set(v.items.map(i=>i.snapshotId)).size!==v.items.length||!shape(v.pagination,["limit","nextCursor"])||v.pagination.limit!==input.limit||!(v.pagination.nextCursor===null||str(v.pagination.nextCursor,2048)&&v.pagination.nextCursor!==input.cursor))return false;
 return input.cursor!==null||(v.items.length>0&&v.items[0].snapshotId===input.snapshot&&covEqual(v.coverage,v.items[0].coverage));
}
export const nextSnapshotQuery=(input,page)=>snapshotPageContract(page,input)&&page.pagination.nextCursor!==null?Object.freeze({...input,cursor:page.pagination.nextCursor}):null;
export function snapshotLink(id){return str(id,64)?"?"+new URLSearchParams({mode:"api",snapshot:id}):null;}
export async function getSnapshots(transport,input,{signal}={}){
 const path=snapshotQuery(input);if(path===null)return {kind:"error",reason:"query"};
 let response;try{response=await transport(path,{method:"GET",headers:{Accept:"application/json"},credentials:"same-origin",cache:"no-store",redirect:"error",signal});}catch{return {kind:"error",reason:signal?.aborted?"cancelled":"transport"};}
 if(response.status!==200)return {kind:"error",reason:"status",status:response.status};
 if(response.headers?.get("content-type")?.split(";")[0].trim().toLowerCase()!=="application/json")return {kind:"error",reason:"media"};
 try{const value=await response.json();return snapshotPageContract(value,input)?{kind:"snapshots",value}:{kind:"error",reason:"contract"};}catch{return {kind:"error",reason:"json"};}
}

// Search parameter is explicit authorization to view that historical pin.
// Never resolve current if the requested pin is absent or invalid remotely.
export async function getSnapshotSelection(transport,search,{signal}={}){
 const params=new URLSearchParams(search);
 if(!params.has("snapshot")){
   const result=await getCurrent(transport,{signal});
   return result.kind==="current"?{kind:"selection",value:result.value,history:null}:result;
 }
 if(params.getAll("snapshot").length!==1)return {kind:"error",reason:"query"};
 const input={snapshot:params.get("snapshot"),limit:25,cursor:null};
 const result=await getSnapshots(transport,input,{signal});
 return result.kind==="snapshots"?{kind:"selection",value:{snapshotId:result.value.snapshotId,coverage:result.value.coverage,warnings:result.value.warnings,item:result.value.items[0]},history:result.value}:result;
}
