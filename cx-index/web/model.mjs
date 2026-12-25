// Read-only fixture query model, later replaced by pinned /api/v1 adapter.
import {catalog,capabilityNames,packageDetails} from "./fixture.mjs";
export const defaultState=Object.freeze({q:"",provider:"",capability:"",target:"",sort:"relevance",snapshot:catalog.snapshotId,view:"home",packageId:"",tab:"readme"});
const sorts=new Set(["relevance","name","observed"]), targets=new Set(["linux-x64","windows-x64","unknown"]), providers=new Set(catalog.providers.map(s=>s.id));
export function readState(search){
  const p=new URLSearchParams(search), state={...defaultState};
  for(const field of ["q","provider","capability","target","sort","snapshot"]) if(p.has(field)) state[field]=p.get(field);
  state.q=state.q.trim();
  state.view=p.get("view")==="results"||["q","provider","capability","target","sort"].some(k=>p.has(k))?"results":"home";
  if(p.get("view")==="package"){state.view="package";state.packageId=p.get("id")??"";state.tab=p.get("tab")??"readme";}
  return state;
}
export function toSearch(state){
  const p=new URLSearchParams();
  for(const field of ["q","provider","capability","target","sort","snapshot"]) if(state[field]&&state[field]!==defaultState[field])p.set(field,state[field]);
  if(state.view==="package"){p.set("view","package");p.set("snapshot",state.snapshot);p.set("id",state.packageId);p.set("tab",state.tab);}
  if(state.view==="results"){p.set("view","results");p.set("snapshot",state.snapshot);}
  return p.size?"?"+p.toString():"";
}
export function query(state){
  const unknown=field=>({kind:"error",field,items:[],coverage:catalog.coverage});
  if(state.snapshot!==catalog.snapshotId)return unknown("snapshot");
  if(state.q.length>200)return unknown("q");
  if(state.provider&&!providers.has(state.provider))return unknown("provider");
  if(state.capability&&!Object.hasOwn(capabilityNames,state.capability))return unknown("capability");
  if(state.target&&!targets.has(state.target))return unknown("target");
  if(!sorts.has(state.sort))return unknown("sort");
  const words=state.q.toLowerCase().split(/\s+/).filter(Boolean);
  let rows=catalog.packages.filter(row=>{
    const haystack=[row.name,row.provider,row.registry,row.description].join(" ").toLowerCase();
    return words.every(word=>haystack.includes(word))&&(!state.provider||row.provider===state.provider)&&
      (!state.capability||row.capability===state.capability)&&(!state.target||(state.target==="unknown"?row.targets.length===0:row.targets.includes(state.target)));
  });
  const ascii=(a,b)=>a<b?-1:a>b?1:0;
  const score=row=>row.name.toLowerCase()===state.q.toLowerCase()?2:row.name.toLowerCase().startsWith(state.q.toLowerCase())&&state.q?1:0;
  rows=[...rows].sort((a,b)=>(state.sort==="observed"?ascii(b.observedAt,a.observedAt):state.sort==="name"?ascii(a.name,b.name):score(b)-score(a))||ascii(a.id,b.id));
  return {kind:rows.length?"results":"empty",items:rows,coverage:catalog.coverage,snapshotId:catalog.snapshotId};
}
export function coordinate(row){return [row.provider,row.registry,row.name].join("/")+"@"+row.version+(row.revision===null?"":"#"+row.revision);}

export const detailTabs=Object.freeze(["readme","versions","variants","features","dependencies","provenance"]);
export function detail(state){
  if(state.snapshot!==catalog.snapshotId)return {kind:"error",field:"snapshot"};
  if(state.packageId.length>120||!/^fixture-[a-z0-9-]+$/.test(state.packageId))return {kind:"error",field:"id"};
  if(!detailTabs.includes(state.tab))return {kind:"error",field:"tab"};
  const row=catalog.packages.find(row=>row.id===state.packageId);
  if(!row)return {kind:"unobserved",coverage:catalog.coverage};
  const info=Object.hasOwn(packageDetails,row.id)?packageDetails[row.id]:undefined;
  return {kind:"package",row,info:info??{},snapshotId:catalog.snapshotId};
}
