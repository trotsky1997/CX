// The shared local cursor contract is an INPUT fixture, not a published index.
// No inference of deletion/withdrawal from absence, or version ordering by spelling.
export function historyProjection(fixture,selected){
  if(fixture?.format!=="cx-index-snapshot-cursor-fixture/1")return {kind:"error",reason:"format"};
  const views=Object.values(fixture.snapshots??{});
  if(!views.length||views.length>16)return {kind:"error",reason:"scope"};
  const ids=new Set();
  for(const v of views){
    const id=v?.manifest?.snapshotId;
    if(typeof id!=="string"||ids.has(id)||!Array.isArray(v.records)||v.records.length>100||!Array.isArray(v.manifest.sources)||v.manifest.sources.length>256)return {kind:"error",reason:"scope"};
    ids.add(id);
  }
  const view=views.find(v=>v.manifest.snapshotId===selected);
  if(!view)return {kind:"error",reason:"snapshot"};
  const snapshots=views.map(v=>({id:v.manifest.snapshotId,coverage:v.coverage?.status??"unknown",recordCount:v.records.length,sourceCount:v.manifest.sources.length}));
  const sources=view.manifest.sources.map(s=>({id:s.id,provider:s.provider,registry:s.registry,checkpoint:s.snapshot?.id??null,current:s.coverage?.status??"unknown",history:"unknown",target:"unknown"}));
  const releases=view.records.map(r=>({id:r.id,coordinate:[r.identity.provider,r.identity.registry,r.identity.name].join("/")+"@"+r.identity.version,revision:r.identity.revision??null,abi:r.identity.variant?.abi??null,architecture:r.identity.variant?.architecture??null,sources:r.sourceIds??[]}));
  return {kind:"history",selected,snapshots,sources,releases,coverage:view.coverage?.status??"unknown"};
}
export function historySearch(snapshot){return "?view=history&snapshot="+encodeURIComponent(snapshot);}
