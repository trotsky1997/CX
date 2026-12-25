// First real transport client: explicit same-origin GET only, no demo fallback.
const states=new Set(["complete","partial","blocked","sample","failed","unknown"]);
const object=v=>v!==null&&typeof v==="object"&&!Array.isArray(v);
const shape=(v,keys)=>object(v)&&Object.keys(v).length===keys.length&&keys.every(k=>Object.hasOwn(v,k));
const str=(v,max)=>typeof v==="string"&&v.length>=1&&v.length<=max;
const nullable=(v,p)=>v===null||p(v);
const count=v=>Number.isSafeInteger(v)&&v>=0;
function source(v){
 return shape(v,["sourceId","provider","registry","current","history","target","requestedScope","actualScope","observedRecordCount"])&&
  str(v.sourceId,512)&&str(v.provider,64)&&str(v.registry,64)&&["current","history","target"].every(k=>states.has(v[k]))&&
  nullable(v.requestedScope,x=>str(x,1024))&&nullable(v.actualScope,x=>str(x,1024))&&nullable(v.observedRecordCount,count);
}
function coverage(v){
 return shape(v,["scopeBasis","status","sources"])&&v.scopeBasis==="declared-sources-only"&&states.has(v.status)&&Array.isArray(v.sources)&&v.sources.length<=256&&v.sources.every(source)&&new Set(v.sources.map(s=>s.sourceId)).size===v.sources.length;
}
function equivalentCoverage(a,b){
 return a.status===b.status&&a.scopeBasis===b.scopeBasis&&a.sources.length===b.sources.length&&a.sources.every(s=>{const t=b.sources.find(x=>x.sourceId===s.sourceId);return !!t&&Object.keys(s).every(k=>Object.is(s[k],t[k]));});
}
function dateTime(v){return typeof v==="string"&&/^\d{4}-\d{2}-\d{2}T\d{2}:\d{2}:\d{2}(?:\.\d+)?(?:Z|[+-]\d{2}:\d{2})$/i.test(v)&&Number.isFinite(Date.parse(v));}
export function currentContract(v){
 return shape(v,["format","kind","snapshotId","coverage","warnings","item"])&&v.format==="cx-catalog-http/1"&&v.kind==="current-snapshot"&&str(v.snapshotId,64)&&coverage(v.coverage)&&
 Array.isArray(v.warnings)&&v.warnings.length<=100&&v.warnings.every(w=>shape(w,["code","message"])&&str(w.code,64)&&str(w.message,1024))&&
 shape(v.item,["snapshotId","coverage","publishedAt"])&&v.item.snapshotId===v.snapshotId&&coverage(v.item.coverage)&&equivalentCoverage(v.coverage,v.item.coverage)&&nullable(v.item.publishedAt,dateTime);
}
export function modeOf(search){const p=new URLSearchParams(search);if(!p.has("mode")||p.get("mode")==="fixture")return "fixture";return p.get("mode")==="api"?"api":"invalid";}
export async function getCurrent(transport,{signal}={}){
 let response;
 try{response=await transport("/api/v1/snapshots/current",{method:"GET",headers:{Accept:"application/json"},credentials:"same-origin",cache:"no-store",redirect:"error",signal});}
 catch{return {kind:"error",reason:signal?.aborted?"cancelled":"transport"};}
 if(response.status!==200)return {kind:"error",reason:"status",status:response.status};
 if(response.headers?.get("content-type")?.split(";")[0].trim().toLowerCase()!=="application/json")return {kind:"error",reason:"media"};
 try{const value=await response.json();return currentContract(value)?{kind:"current",value}:{kind:"error",reason:"contract"};}
 catch{return {kind:"error",reason:"json"};}
}

// Package reader supports explicit pinned snapshot, literal query and source filters.
// Target/capability are deliberately not inputs of this incremental UI reader.
const boundedLength=(v,max)=>typeof v==="string"&&v.length<=max;
const sorts=new Set(["relevance","name","provider"]);
export function packageQuery(input){
 if(!shape(input,["snapshot","query","provider","registry","name","sort","limit","cursor"])||!str(input.snapshot,64)||!boundedLength(input.query,512)||!boundedLength(input.provider,64)||!boundedLength(input.registry,64)||!boundedLength(input.name,256)||!sorts.has(input.sort)||!Number.isInteger(input.limit)||input.limit<1||input.limit>100||!nullable(input.cursor,x=>str(x,2048)))return null;
 const p=new URLSearchParams();
 for(const k of ["snapshot","query","provider","registry","name","sort","limit","cursor"])if(input[k]!==""&&input[k]!==null)p.set(k,String(input[k]));
 return "/api/v1/packages?"+p.toString();
}
const warning=w=>shape(w,["code","message"])&&str(w.code,64)&&str(w.message,1024);
function packageSummary(v){
 return shape(v,["packageId","coordinate","description","coverage"])&&str(v.packageId,512)&&
 shape(v.coordinate,["provider","registry","name"])&&str(v.coordinate.provider,64)&&str(v.coordinate.registry,64)&&str(v.coordinate.name,256)&&
 nullable(v.description,x=>boundedLength(x,2048))&&states.has(v.coverage);
}
export function packageContract(v,input){
 return shape(v,["format","kind","snapshotId","coverage","warnings","items","pagination"])&&v.format==="cx-catalog-http/1"&&v.kind==="package-page"&&v.snapshotId===input.snapshot&&coverage(v.coverage)&&
 Array.isArray(v.warnings)&&v.warnings.length<=100&&v.warnings.every(warning)&&Array.isArray(v.items)&&v.items.length<=input.limit&&v.items.every(packageSummary)&&new Set(v.items.map(i=>i.packageId)).size===v.items.length&&
 shape(v.pagination,["limit","nextCursor"])&&v.pagination.limit===input.limit&&nullable(v.pagination.nextCursor,x=>str(x,2048)&&x!==input.cursor);
}
export function nextPackageQuery(input,page){
 if(!packageContract(page,input)||page.pagination.nextCursor===null)return null;
 return Object.freeze({...input,cursor:page.pagination.nextCursor});
}
export async function getPackages(transport,input,{signal}={}){
 const route=packageQuery(input);if(route===null)return {kind:"error",reason:"query"};
 let response;try{response=await transport(route,{method:"GET",headers:{Accept:"application/json"},credentials:"same-origin",cache:"no-store",redirect:"error",signal});}catch{return {kind:"error",reason:signal?.aborted?"cancelled":"transport"};}
 if(response.status!==200)return {kind:"error",reason:"status",status:response.status};
 if(response.headers?.get("content-type")?.split(";")[0].trim().toLowerCase()!=="application/json")return {kind:"error",reason:"media"};
 try{const value=await response.json();return packageContract(value,input)?{kind:"packages",value}:{kind:"error",reason:"contract"};}catch{return {kind:"error",reason:"json"};}
}

// A detail URL binds one source-qualified package ID to one selected snapshot.
// Never reinterpret opaque IDs as a name or a row number.
export function packageDetailPath(input){
 const valid=(v,max)=>str(v,max)&&new TextEncoder().encode(v).length<=max&&!/[\x00-\x1f\x7f]/.test(v);
 if(!shape(input,["snapshot","packageId"])||!valid(input.snapshot,64)||!valid(input.packageId,512)||[".",".."].includes(input.packageId))return null;
 try{return "/api/v1/packages/"+encodeURIComponent(input.packageId).replace(/[!'()*]/g,c=>"%"+c.charCodeAt(0).toString(16).toUpperCase())+"?"+new URLSearchParams({snapshot:input.snapshot});}catch{return null;}
}
export function packageDetailLink(input){
 if(packageDetailPath(input)===null)return null;
 return "?"+new URLSearchParams({mode:"api",view:"package",snapshot:input.snapshot,id:input.packageId});
}
export function readPackageDetail(search){
 const p=new URLSearchParams(search);
 if(p.get("mode")!=="api"||p.get("view")!=="package")return null;
 const input={snapshot:p.get("snapshot"),packageId:p.get("id")};
 return packageDetailPath(input)===null?null:input;
}
export function packageDetailContract(v,input){
 return shape(v,["format","kind","snapshotId","coverage","warnings","item"])&&v.format==="cx-catalog-http/1"&&v.kind==="package-detail"&&v.snapshotId===input.snapshot&&coverage(v.coverage)&&Array.isArray(v.warnings)&&v.warnings.length<=100&&v.warnings.every(warning)&&packageSummary(v.item)&&v.item.packageId===input.packageId;
}
export async function getPackageDetail(transport,input,{signal}={}){
 const route=packageDetailPath(input);if(route===null)return {kind:"error",reason:"query"};
 let response;try{response=await transport(route,{method:"GET",headers:{Accept:"application/json"},credentials:"same-origin",cache:"no-store",redirect:"error",signal});}catch{return {kind:"error",reason:signal?.aborted?"cancelled":"transport"};}
 if(response.status!==200){
   const failure={kind:"error",reason:"status",status:response.status};
   if(response.headers?.get("content-type")?.split(";")[0].trim().toLowerCase()==="application/problem+json"){
     try{const p=await response.json();if(object(p)&&p.status===response.status&&str(p.type,2048)&&str(p.title,256)&&str(p.code,64)&&str(p.detail,1024)&&p.snapshotId===input.snapshot)return {...failure,code:p.code};}catch{}
   }
   return failure;
 }
 if(response.headers?.get("content-type")?.split(";")[0].trim().toLowerCase()!=="application/json")return {kind:"error",reason:"media"};
 try{const value=await response.json();return packageDetailContract(value,input)?{kind:"detail",value}:{kind:"error",reason:"contract"};}catch{return {kind:"error",reason:"json"};}
}

// Actual native route is /versions, with stable release identity order,
// not semantic version ranking. Cursor is opaque.
const availability=new Set(["observed","withdrawn","removed","not-observed","unknown"]);
const capabilityKinds=new Set(["native-source","source","binary","headers","auto-payload","payload","metadata-only","unknown"]);
const boolOrNull=v=>v===null||typeof v==="boolean";
function capabilityContract(v){
 return shape(v,["kind","metadataOnly","consumptionAllowed"])&&capabilityKinds.has(v.kind)&&boolOrNull(v.metadataOnly)&&boolOrNull(v.consumptionAllowed)&&
 (v.kind!=="metadata-only"||(v.metadataOnly===true&&v.consumptionAllowed===false))&&
 (v.metadataOnly!==true||v.consumptionAllowed===false)&&
 (v.consumptionAllowed!==true||(v.metadataOnly===false&&!["metadata-only","unknown"].includes(v.kind)));
}
function releaseContract(v,input){
 const keys=["provider","registry","name","version","versionScheme","revision","variant"];
 return shape(v,["releaseId","packageId","coordinate","capability","availability","yanked","provenance"])&&str(v.releaseId,512)&&v.packageId===input.packageId&&
 shape(v.coordinate,keys)&&str(v.coordinate.provider,64)&&str(v.coordinate.registry,64)&&str(v.coordinate.name,256)&&boundedLength(v.coordinate.version,256)&&nullable(v.coordinate.versionScheme,x=>str(x,64))&&object(v.coordinate.variant)&&
 capabilityContract(v.capability)&&availability.has(v.availability)&&boolOrNull(v.yanked)&&Array.isArray(v.provenance)&&v.provenance.length<=100&&v.provenance.every(p=>shape(p,["sourceId","checkpoint","publicLocator"])&&str(p.sourceId,512)&&nullable(p.checkpoint,x=>str(x,1024))&&nullable(p.publicLocator,x=>str(x,2048)));
}
export function releaseQuery(input){
 if(!shape(input,["snapshot","packageId","limit","cursor"])||!Number.isInteger(input.limit)||input.limit<1||input.limit>100||!nullable(input.cursor,x=>str(x,2048)))return null;
 const base=packageDetailPath({snapshot:input.snapshot,packageId:input.packageId});
 if(base===null)return null;
 const params=new URLSearchParams({snapshot:input.snapshot,limit:String(input.limit)});
 if(input.cursor!==null)params.set("cursor",input.cursor);
 return base.split("?")[0]+"/versions?"+params.toString();
}
export function releasePageContract(v,input){
 return shape(v,["format","kind","snapshotId","coverage","warnings","items","pagination"])&&v.format==="cx-catalog-http/1"&&v.kind==="release-page"&&v.snapshotId===input.snapshot&&coverage(v.coverage)&&
 Array.isArray(v.warnings)&&v.warnings.length<=100&&v.warnings.every(warning)&&Array.isArray(v.items)&&v.items.length<=input.limit&&v.items.every(row=>releaseContract(row,input))&&new Set(v.items.map(i=>i.releaseId)).size===v.items.length&&
 shape(v.pagination,["limit","nextCursor"])&&v.pagination.limit===input.limit&&nullable(v.pagination.nextCursor,x=>str(x,2048)&&x!==input.cursor);
}
export function nextReleaseQuery(input,page){
 if(!releasePageContract(page,input)||page.pagination.nextCursor===null)return null;
 return Object.freeze({...input,cursor:page.pagination.nextCursor});
}
export async function getReleases(transport,input,{signal}={}){
 const route=releaseQuery(input);if(route===null)return {kind:"error",reason:"query"};
 let response;try{response=await transport(route,{method:"GET",headers:{Accept:"application/json"},credentials:"same-origin",cache:"no-store",redirect:"error",signal});}catch{return {kind:"error",reason:signal?.aborted?"cancelled":"transport"};}
 if(response.status!==200)return {kind:"error",reason:"status",status:response.status};
 if(response.headers?.get("content-type")?.split(";")[0].trim().toLowerCase()!=="application/json")return {kind:"error",reason:"media"};
 try{const value=await response.json();return releasePageContract(value,input)?{kind:"releases",value}:{kind:"error",reason:"contract"};}catch{return {kind:"error",reason:"json"};}
}

// Release identity is raw stable ID from the selected package's release response.
export function releaseDetailPath(input){
 if(!shape(input,["snapshot","packageId","releaseId"])||packageDetailPath({snapshot:input.snapshot,packageId:input.packageId})===null)return null;
 const route=packageDetailPath({snapshot:input.snapshot,packageId:input.releaseId});
 return route===null?null:route.replace("/api/v1/packages/","/api/v1/releases/");
}
export function releaseDetailLink(input){
 if(releaseDetailPath(input)===null)return null;
 return "?"+new URLSearchParams({mode:"api",view:"release",snapshot:input.snapshot,id:input.releaseId,package:input.packageId});
}
export function readReleaseDetail(search){
 const p=new URLSearchParams(search),input={snapshot:p.get("snapshot"),packageId:p.get("package"),releaseId:p.get("id")};
 return p.get("mode")==="api"&&p.get("view")==="release"&&releaseDetailPath(input)!==null?input:null;
}
export function releaseDetailContract(v,input){
 return shape(v,["format","kind","snapshotId","coverage","warnings","item"])&&v.format==="cx-catalog-http/1"&&v.kind==="release-detail"&&v.snapshotId===input.snapshot&&coverage(v.coverage)&&Array.isArray(v.warnings)&&v.warnings.length<=100&&v.warnings.every(warning)&&releaseContract(v.item,input)&&v.item.releaseId===input.releaseId;
}
export async function getReleaseDetail(transport,input,{signal}={}){
 const route=releaseDetailPath(input);if(route===null)return {kind:"error",reason:"query"};
 let response;try{response=await transport(route,{method:"GET",headers:{Accept:"application/json"},credentials:"same-origin",cache:"no-store",redirect:"error",signal});}catch{return {kind:"error",reason:signal?.aborted?"cancelled":"transport"};}
 if(response.status!==200){
   const failure={kind:"error",reason:"status",status:response.status};
   if(response.headers?.get("content-type")?.split(";")[0].trim().toLowerCase()==="application/problem+json"){
     try{const p=await response.json();if(object(p)&&p.status===response.status&&str(p.type,2048)&&str(p.title,256)&&str(p.code,64)&&str(p.detail,1024)&&p.snapshotId===input.snapshot)return {...failure,code:p.code};}catch{}
   }
   return failure;
 }
 if(response.headers?.get("content-type")?.split(";")[0].trim().toLowerCase()!=="application/json")return {kind:"error",reason:"media"};
 try{const value=await response.json();return releaseDetailContract(value,input)?{kind:"release",value}:{kind:"error",reason:"contract"};}catch{return {kind:"error",reason:"json"};}
}

export const dependencyRoles=Object.freeze(["","build","host","target","run","test","optional","unknown"]);
export function dependencyQuery(input){
 if(!shape(input,["snapshot","packageId","releaseId","limit","cursor","role"])||!Number.isInteger(input.limit)||input.limit<1||input.limit>100||!nullable(input.cursor,x=>str(x,2048))||!dependencyRoles.includes(input.role))return null;
 const base=releaseDetailPath({snapshot:input.snapshot,packageId:input.packageId,releaseId:input.releaseId});
 if(base===null)return null;
 const params=new URLSearchParams({snapshot:input.snapshot,limit:String(input.limit)});
 if(input.role)params.set("role",input.role);
 if(input.cursor!==null)params.set("cursor",input.cursor);
 return base.split("?")[0]+"/dependencies?"+params.toString();
}
function dependencyObservation(v,input){
 return shape(v,["ownerReleaseId","recordId","name","provider","registry","role","versionExpression","condition","unresolved","raw","consumptionAllowed"])&&v.ownerReleaseId===input.releaseId&&str(v.recordId,512)&&str(v.name,256)&&nullable(v.provider,x=>str(x,64))&&nullable(v.registry,x=>str(x,64))&&nullable(v.role,x=>boundedLength(x,64))&&nullable(v.versionExpression,x=>boundedLength(x,1024))&&boolOrNull(v.unresolved)&&(object(v.raw)||typeof v.raw==="string")&&v.consumptionAllowed===false;
}
export function dependencyPageContract(v,input){
 return shape(v,["format","kind","snapshotId","coverage","warnings","items","pagination"])&&v.format==="cx-catalog-http/1"&&v.kind==="dependency-page"&&v.snapshotId===input.snapshot&&coverage(v.coverage)&&Array.isArray(v.warnings)&&v.warnings.length<=100&&v.warnings.every(warning)&&Array.isArray(v.items)&&v.items.length<=input.limit&&v.items.every(row=>dependencyObservation(row,input))&&new Set(v.items.map(i=>i.recordId)).size===v.items.length&&shape(v.pagination,["limit","nextCursor"])&&v.pagination.limit===input.limit&&nullable(v.pagination.nextCursor,x=>str(x,2048)&&x!==input.cursor);
}
export function nextDependencyQuery(input,page){
 return dependencyPageContract(page,input)&&page.pagination.nextCursor!==null?Object.freeze({...input,cursor:page.pagination.nextCursor}):null;
}
export async function getDependencies(transport,input,{signal}={}){
 const route=dependencyQuery(input);if(route===null)return {kind:"error",reason:"query"};
 let response;try{response=await transport(route,{method:"GET",headers:{Accept:"application/json"},credentials:"same-origin",cache:"no-store",redirect:"error",signal});}catch{return {kind:"error",reason:signal?.aborted?"cancelled":"transport"};}
 if(response.status!==200)return {kind:"error",reason:"status",status:response.status};
 if(response.headers?.get("content-type")?.split(";")[0].trim().toLowerCase()!=="application/json")return {kind:"error",reason:"media"};
 try{const value=await response.json();return dependencyPageContract(value,input)?{kind:"dependencies",value}:{kind:"error",reason:"contract"};}catch{return {kind:"error",reason:"json"};}
}

export function dependentQuery(input){
 if(!shape(input,["snapshot","packageId","limit","cursor","role"])||!Number.isInteger(input.limit)||input.limit<1||input.limit>100||!nullable(input.cursor,x=>str(x,2048))||!dependencyRoles.includes(input.role))return null;
 const base=packageDetailPath({snapshot:input.snapshot,packageId:input.packageId});
 if(base===null)return null;
 const params=new URLSearchParams({snapshot:input.snapshot,limit:String(input.limit)});
 if(input.role)params.set("role",input.role);
 if(input.cursor!==null)params.set("cursor",input.cursor);
 return base.split("?")[0]+"/dependents?"+params.toString();
}
function dependentObservation(row,input){
 return object(row)&&str(row.ownerReleaseId,512)&&dependencyObservation(row,{releaseId:row.ownerReleaseId})&&object(row.raw)&&row.raw.sourceTargetState==="explicit-coordinate"&&row.raw.sourceTargetPackageId===input.packageId;
}
export function dependentPageContract(v,input){
 return shape(v,["format","kind","snapshotId","coverage","warnings","items","pagination"])&&v.format==="cx-catalog-http/1"&&v.kind==="dependent-page"&&v.snapshotId===input.snapshot&&coverage(v.coverage)&&Array.isArray(v.warnings)&&v.warnings.length<=100&&v.warnings.every(warning)&&Array.isArray(v.items)&&v.items.length<=input.limit&&v.items.every(row=>dependentObservation(row,input))&&new Set(v.items.map(i=>i.recordId)).size===v.items.length&&shape(v.pagination,["limit","nextCursor"])&&v.pagination.limit===input.limit&&nullable(v.pagination.nextCursor,x=>str(x,2048)&&x!==input.cursor);
}
export function nextDependentQuery(input,page){
 return dependentPageContract(page,input)&&page.pagination.nextCursor!==null?Object.freeze({...input,cursor:page.pagination.nextCursor}):null;
}
export async function getDependents(transport,input,{signal}={}){
 const route=dependentQuery(input);if(route===null)return {kind:"error",reason:"query"};
 let response;try{response=await transport(route,{method:"GET",headers:{Accept:"application/json"},credentials:"same-origin",cache:"no-store",redirect:"error",signal});}catch{return {kind:"error",reason:signal?.aborted?"cancelled":"transport"};}
 if(response.status!==200)return {kind:"error",reason:"status",status:response.status};
 if(response.headers?.get("content-type")?.split(";")[0].trim().toLowerCase()!=="application/json")return {kind:"error",reason:"media"};
 try{const value=await response.json();return dependentPageContract(value,input)?{kind:"dependents",value}:{kind:"error",reason:"contract"};}catch{return {kind:"error",reason:"json"};}
}

function sourceContract(v){
 return shape(v,["coverage","provenance"])&&source(v.coverage)&&shape(v.provenance,["sourceId","checkpoint","publicLocator"])&&v.provenance.sourceId===v.coverage.sourceId&&nullable(v.provenance.checkpoint,x=>str(x,1024))&&nullable(v.provenance.publicLocator,x=>str(x,2048));
}
function snapshotQuery(v){return str(v,64)&&new TextEncoder().encode(v).length<=64&&!/[\x00-\x1f\x7f]/.test(v);}
export function sourceQuery(input){
 if(!shape(input,["snapshot","limit","cursor"])||!snapshotQuery(input.snapshot)||!Number.isInteger(input.limit)||input.limit<1||input.limit>100||!nullable(input.cursor,x=>str(x,2048)))return null;
 const p=new URLSearchParams({snapshot:input.snapshot,limit:String(input.limit)});
 if(input.cursor!==null)p.set("cursor",input.cursor);
 return "/api/v1/sources?"+p.toString();
}
function sourceInCoverage(row,cov){
 const c=cov.sources.find(x=>x.sourceId===row.coverage.sourceId);
 return !!c&&Object.keys(c).every(k=>Object.is(c[k],row.coverage[k]));
}
export function sourcePageContract(v,input){
 return shape(v,["format","kind","snapshotId","coverage","warnings","items","pagination"])&&v.format==="cx-catalog-http/1"&&v.kind==="source-page"&&v.snapshotId===input.snapshot&&coverage(v.coverage)&&Array.isArray(v.warnings)&&v.warnings.length<=100&&v.warnings.every(warning)&&Array.isArray(v.items)&&v.items.length<=input.limit&&v.items.every(s=>sourceContract(s)&&sourceInCoverage(s,v.coverage))&&new Set(v.items.map(i=>i.coverage.sourceId)).size===v.items.length&&shape(v.pagination,["limit","nextCursor"])&&v.pagination.limit===input.limit&&nullable(v.pagination.nextCursor,x=>str(x,2048)&&x!==input.cursor);
}
export function nextSourceQuery(input,page){return sourcePageContract(page,input)&&page.pagination.nextCursor!==null?Object.freeze({...input,cursor:page.pagination.nextCursor}):null;}
export function sourceDetailPath(input){
 if(!shape(input,["snapshot","sourceId"]))return null;
 const base=packageDetailPath({snapshot:input.snapshot,packageId:input.sourceId});
 return base===null?null:base.replace("/api/v1/packages/","/api/v1/sources/");
}
export function sourceDetailLink(input){return sourceDetailPath(input)===null?null:"?"+new URLSearchParams({mode:"api",view:"source",snapshot:input.snapshot,id:input.sourceId});}
export function readSourceDetail(search){
 const p=new URLSearchParams(search),input={snapshot:p.get("snapshot"),sourceId:p.get("id")};
 return p.get("mode")==="api"&&p.get("view")==="source"&&sourceDetailPath(input)!==null?input:null;
}
export function sourceDetailContract(v,input){
 return shape(v,["format","kind","snapshotId","coverage","warnings","item"])&&v.format==="cx-catalog-http/1"&&v.kind==="source-detail"&&v.snapshotId===input.snapshot&&coverage(v.coverage)&&Array.isArray(v.warnings)&&v.warnings.length<=100&&v.warnings.every(warning)&&sourceContract(v.item)&&v.item.coverage.sourceId===input.sourceId&&sourceInCoverage(v.item,v.coverage);
}
async function getSourceRepresentation(transport,route,check,kind,input,{signal}={}){
 if(route===null)return {kind:"error",reason:"query"};
 let response;try{response=await transport(route,{method:"GET",headers:{Accept:"application/json"},credentials:"same-origin",cache:"no-store",redirect:"error",signal});}catch{return {kind:"error",reason:signal?.aborted?"cancelled":"transport"};}
 const media=response.headers?.get("content-type")?.split(";")[0].trim().toLowerCase();
 if(response.status!==200){
 const failure={kind:"error",reason:"status",status:response.status};
 if(media==="application/problem+json")try{const p=await response.json();if(object(p)&&p.status===response.status&&str(p.type,2048)&&str(p.title,256)&&str(p.code,64)&&str(p.detail,1024)&&p.snapshotId===input.snapshot)return {...failure,code:p.code};}catch{}
 return failure;
 }
 if(media!=="application/json")return {kind:"error",reason:"media"};
 try{const value=await response.json();return check(value,input)?{kind,value}:{kind:"error",reason:"contract"};}catch{return {kind:"error",reason:"json"};}
}
export const getSources=(transport,input,options)=>getSourceRepresentation(transport,sourceQuery(input),sourcePageContract,"sources",input,options);
export const getSourceDetail=(transport,input,options)=>getSourceRepresentation(transport,sourceDetailPath(input),sourceDetailContract,"source",input,options);
