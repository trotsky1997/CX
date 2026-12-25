import {readSearchLink,searchLink} from "./search-link.mjs";
import {getSnapshotSelection,getSnapshots,nextSnapshotQuery,snapshotLink} from "./snapshot-api.mjs";
import {modeOf,getCurrent,getPackages,nextPackageQuery,packageDetailLink,readPackageDetail,getPackageDetail,getReleases,nextReleaseQuery,releaseDetailLink,readReleaseDetail,getReleaseDetail,getDependencies,nextDependencyQuery,getDependents,nextDependentQuery,getSources,nextSourceQuery,sourceDetailLink,readSourceDetail,getSourceDetail} from "./current-api.mjs";
import {relationshipFixture} from "./relationship-fixture.mjs";
import {relationships} from "./relationships.mjs";
import {historyProjection,historySearch} from "./history.mjs";
import {catalog,capabilityNames} from "./fixture.mjs";
import {defaultState,readState,toSearch,query,coordinate,detail,detailTabs} from "./model.mjs";
const $=id=>document.getElementById(id);
let state=readState(location.search);
const create=(tag,text,className)=>{const item=document.createElement(tag);if(text!==undefined)item.textContent=text;if(className)item.className=className;return item;};
function rowView(row){
  const article=create("article",undefined,"package");article.dataset.packageId=row.id;
  const heading=create("h3");const link=create("a",row.name,"package-name");link.href=toSearch({...defaultState,view:"package",packageId:row.id,snapshot:state.snapshot});
  heading.append(link,create("span",row.version+(row.revision===null?"":"#"+row.revision),"version"));
  article.append(heading,create("div",coordinate(row),"coord"),create("p",row.description));
  const meta=create("div",row.provider+" / "+row.registry+" · "+(row.license??"License unknown")+" · Observed "+row.observedAt,"meta");
  const badges=create("div",undefined,"badges");
  badges.append(create("span",capabilityNames[row.capability],"badge "+row.capability));
  for(const target of row.targets.length?row.targets:["Target unknown"])badges.append(create("span",target,"badge"));
  article.append(meta,badges);return article;
}
function navigate(next){state=next;history.pushState(null,"",location.pathname+toSearch(state));render();}
const tabLabel={readme:"README",versions:"Versions",variants:"Variants",features:"Features",dependencies:"Dependencies",provenance:"Provenance"};
function table(headers,rows){
  const element=create("table"),head=create("thead"),tr=create("tr");for(const label of headers){const cell=create("th",label);cell.scope="col";tr.append(cell);}head.append(tr);element.append(head);
  const body=create("tbody");for(const values of rows){const row=create("tr");for(const value of values){const cell=create("td");if(value instanceof HTMLElement)cell.append(value);else cell.textContent=String(value??"Unknown");row.append(cell);}body.append(row);}element.append(body);
  const wrap=create("div",undefined,"detail-table");wrap.append(element);return wrap;
}
function renderDetail(){
  const result=detail(state),available=result.kind==="package";
  $("detail-error").hidden=available;$("detail-body").hidden=!available;
  if(!available){$("detail-error-text").textContent=result.kind==="unobserved"?"This source-qualified record was not observed in the partial fixture. Its absence does not prove nonexistence.":result.field==="snapshot"?"The requested snapshot is unavailable locally.":"The package identifier or section is invalid.";return;}
  const {row,info}=result;
  $("detail-heading").textContent=row.name+" "+row.version;
  $("detail-coordinate").textContent=coordinate(row);$("detail-description").textContent=row.description;
  $("detail-tabs").replaceChildren(...detailTabs.map(tab=>{const link=create("a",tabLabel[tab]);link.href=toSearch({...state,tab});if(tab===state.tab)link.setAttribute("aria-current","page");return link;}));
  const content=$("detail-content"),heading=create("h2",tabLabel[state.tab]);heading.id="detail-section-heading";content.replaceChildren(heading);
  const notice=text=>content.append(create("p",text,"notice"));
  if(state.tab==="readme"){if(info.readme)for(const line of info.readme)content.append(create("p",line));else notice("README not observed in this fixture.");}
  else if(state.tab==="dependencies"){
    content.append(create("h3","Catalog fixture observations"));
    if(!info.dependencies)notice("Dependencies not observed in this catalog fixture.");
    else if(!info.dependencies.length)notice("No entries recorded in this catalog fixture.");
    else content.append(table(["Dependency","Role","Constraint","Condition","Resolution"],info.dependencies.map(v=>[v.name,v.role,v.constraint,v.condition,v.resolution])));
    notice("Separate synthetic relationship test fixture; these edges are not upstream or resolver evidence.");
    for(const direction of ["out","in"]){
      const projection=relationships(relationshipFixture,row.id,result.snapshotId,{direction});
      const title=create("h3",direction==="out"?"Dependencies":"Dependents");content.append(title);
      if(projection.kind!=="relationships"){notice("Relationship test fixture not observed for this identity.");continue;}
      const {rows,truncated,expanded}=projection;
      content.append(create("p","Coverage "+projection.coverage+" · "+rows.length+" observed edges · "+expanded+" expanded records · depth limit "+projection.depth+(truncated?" · Truncated":" · Within displayed bounds")+".","meta"));
      if(!rows.length){notice("No matching edges recorded in this partial relationship fixture.");continue;}
      const list=create("ol",undefined,"relationship-graph");list.setAttribute("aria-label",title.textContent+" relationship paths");
      for(const edge of rows){const item=create("li","Level "+edge.depth+": "+edge.from+" → "+edge.to+" · "+edge.resolution);item.style.setProperty("--level",String(edge.depth-1));list.append(item);}
      content.append(list);
      const alternative=table(["Level","From","To","Role","Condition","Observation","Source"],rows.map(e=>[e.depth,e.from,e.to,e.role,e.condition,e.resolution,e.sourceId]));
      alternative.tabIndex=0;alternative.setAttribute("role","region");alternative.setAttribute("aria-label",title.textContent+" table (scrollable)");content.append(alternative);
      const p=projection.provenance;
      content.append(table(["Fixture source","Checkpoint"],[[p.sourceId,p.checkpoint]]));
    }
  }
  else if(state.tab==="provenance")content.append(table(["Field","Value"],[["Provider",row.provider],["Registry",row.registry],["Source-qualified ID",row.id],["Snapshot",result.snapshotId],["Observed",row.observedAt],["Coverage",catalog.coverage],["Evidence","Synthetic fixture only"]]));
  else{
    const data=info[state.tab];
    if(!data)notice("Not observed in this fixture.");
    else if(!data.length)notice("No entries recorded in this fixture.");
    else if(state.tab==="versions")content.append(table(["Version","Revision","State"],data.map(v=>[v.version,v.revision??"None recorded",v.status])));
    else if(state.tab==="variants")content.append(table(["Target","ABI","State"],data.map(v=>[v.target,v.abi,v.status])));
    else if(state.tab==="features")content.append(table(["Feature","Description"],data.map(v=>[v.name,v.description])));
    else content.append(table(["Dependency","Role","Constraint","Condition","Resolution"],data.map(v=>[v.name,v.role,v.constraint,v.condition,v.resolution])));
  }
  const meta=$("detail-meta"),list=create("dl");for(const [label,value] of [["Provider",row.provider],["Registry",row.registry],["Snapshot",result.snapshotId],["License",row.license??"Unknown"],["Capability",capabilityNames[row.capability]],["Observed",row.observedAt],["State",row.status]])list.append(create("dt",label),create("dd",value));
  meta.replaceChildren(create("h2","Package metadata"),list,create("p","Installation unavailable: this synthetic fixture supplies no verified compatible artifact.","notice"));
}
let historyRequest=0;
async function renderHistory(){
 const token=++historyRequest, selected=new URLSearchParams(location.search).get("snapshot")??"";
 $("history-status").textContent="Loading shared local fixture…";
 $("history-links").replaceChildren();$("history-records").replaceChildren();$("history-sources").replaceChildren();
 try{
   const response=await fetch(new URL("../fixtures/snapshot-cursor-contract.json",import.meta.url));
   if(!response.ok)throw Error("Fixture unavailable");
   const projection=historyProjection(await response.json(),selected);
   if(token!==historyRequest)return;
   if(projection.kind!=="history"){$("history-status").textContent="Requested snapshot or fixture unavailable. No implicit fallback.";return;}
   $("history-status").textContent="Selected "+selected+" · "+projection.coverage+" coverage · "+projection.releases.length+" input records. Missing records do not prove withdrawal.";
   $("history-links").replaceChildren(...projection.snapshots.map(s=>{const a=create("a",s.id+" · "+s.coverage+" · "+s.recordCount+" records");a.href=historySearch(s.id);if(s.id===selected)a.setAttribute("aria-current","page");return a;}));
   const h=create("h2","Observed releases");h.id="history-records-heading";
   $("history-records").append(h,table(["Record","Coordinate","Revision","ABI","Architecture","Sources"],projection.releases.map(r=>[r.id,r.coordinate,r.revision,r.abi,r.architecture,r.sources.join(", ")])));
   $("history-sources").append(create("h2","Source coverage"),table(["Source","Provider / registry","Checkpoint","Current","History","Target"],projection.sources.map(s=>[s.id,s.provider+" / "+s.registry,s.checkpoint,s.current,s.history,s.target])));
 }catch{if(token===historyRequest)$("history-status").textContent="Shared fixture unavailable. Serve the cx-index directory locally; no external fetch or fallback.";}
}
let currentRequest, currentToken=0;
let pinnedSnapshot=null,packageRequest,packageToken=0,nextQuery=null;
function resetPackages(){
 packageRequest?.abort();++packageToken;pinnedSnapshot=null;nextQuery=null;
 $("api-search-area").hidden=true;$("api-next").hidden=true;
 $("api-package-results").replaceChildren();$("api-package-status").textContent="";
}
async function showPackages(input){
 packageRequest?.abort();const token=++packageToken;packageRequest=new AbortController();nextQuery=null;
 $("api-next").hidden=true;$("api-package-results").replaceChildren();$("api-package-status").textContent="Loading pinned package page…";
 const result=await getPackages(fetch,input,{signal:packageRequest.signal});
 if(token!==packageToken)return;
 if(result.kind!=="packages"){$("api-package-status").textContent="Package query unavailable ("+(result.status??result.reason)+"). No snapshot substitution or fixture fallback.";return;}
 const page=result.value;
 $("api-package-status").textContent="Snapshot "+page.snapshotId+" · "+page.coverage.status+" coverage · "+page.items.length+" records on this page"+(page.items.length?"":"; absence does not prove nonexistence under incomplete coverage.");
 for(const w of page.warnings)$("api-package-results").append(create("p",w.code+": "+w.message,"notice"));
 for(const item of page.items){const row=create("article",undefined,"package"),heading=create("h3"),link=packageDetailLink({snapshot:page.snapshotId,packageId:item.packageId});if(link){const a=create("a",item.coordinate.name);a.href=link;heading.append(a);}else heading.textContent=item.coordinate.name;row.append(heading,create("p",item.coordinate.provider+" / "+item.coordinate.registry+" · "+item.packageId,"coord"),create("p",item.description??"Description unknown"),create("p",item.coverage+" coverage","meta"));$("api-package-results").append(row);}
 nextQuery=nextPackageQuery(input,page);$("api-next").hidden=nextQuery===null;
}
function navigateSearch(input){
 const href=searchLink(input);if(!href){$("api-package-status").textContent="Invalid search query.";return;}
 if(location.search!==href) history.pushState(null,"",href);
 showPackages(input);
}
$("api-package-form").addEventListener("submit",event=>{
 event.preventDefault();if(pinnedSnapshot===null)return;
 const f=event.currentTarget.elements;
 navigateSearch(Object.freeze({snapshot:pinnedSnapshot,query:f.query.value,provider:f.provider.value,registry:f.registry.value,name:f.namedItem("name").value,sort:f.sort.value,limit:Number(f.limit.value),cursor:null}));
});
$("api-next").addEventListener("click",()=>{if(nextQuery)navigateSearch(nextQuery);});
let sourceRequest,sourceToken=0,nextSource=null;
function resetSourceList(){
 sourceRequest?.abort();++sourceToken;nextSource=null;
 $("api-source-list").hidden=true;$("api-source-next").hidden=true;$("api-source-list-rows").replaceChildren();$("api-source-list-status").textContent="";
}
async function showSources(input){
 sourceRequest?.abort();const token=++sourceToken;sourceRequest=new AbortController();nextSource=null;
 $("api-source-next").hidden=true;$("api-source-list-rows").replaceChildren();$("api-source-list-status").textContent="Loading declared source scopes…";
 const result=await getSources(fetch,input,{signal:sourceRequest.signal});if(token!==sourceToken)return;
 if(result.kind!=="sources"){$("api-source-list-status").textContent="Pinned source page unavailable ("+(result.status??result.reason)+"). No fallback.";return;}
 const page=result.value;
 $("api-source-list-status").textContent="Snapshot "+page.snapshotId+" · "+page.coverage.status+" declared-source coverage · "+page.items.length+" source scopes on this page. No global completeness claim.";
 const rows=page.items.map(s=>{const c=s.coverage,p=s.provenance,href=sourceDetailLink({snapshot:page.snapshotId,sourceId:c.sourceId});const id=href?create("a",c.sourceId):c.sourceId;if(href)id.href=href;return [id,c.provider,c.registry,c.current,c.history,c.target,c.requestedScope,c.actualScope,c.observedRecordCount,p.checkpoint,p.publicLocator];});
 const alt=table(["Source ID","Provider","Registry","Current","History","Target","Requested scope","Actual scope","Observed records","Checkpoint","Locator"],rows);alt.tabIndex=0;alt.setAttribute("role","region");alt.setAttribute("aria-label","Source scopes table (scrollable)");$("api-source-list-rows").append(alt);
 for(const w of page.warnings)$("api-source-list-rows").append(create("p",w.code+": "+w.message,"notice"));
 nextSource=nextSourceQuery(input,page);$("api-source-next").hidden=nextSource===null;
}
$("api-source-next").addEventListener("click",()=>{if(nextSource)showSources(nextSource);});
let snapshotHistoryRequest,snapshotHistoryToken=0,nextHistory=null;
function resetApiHistory(){
 snapshotHistoryRequest?.abort();++snapshotHistoryToken;nextHistory=null;
 $("api-snapshot-history").hidden=true;$("api-history-next").hidden=true;$("api-history-rows").replaceChildren();$("api-history-status").textContent="";
}
function displaySnapshotPage(input,page){
 $("api-history-status").textContent="Pinned "+page.snapshotId+" · "+page.items.length+" published ancestors on this page (parent-chain order).";
 const rows=page.items.map(r=>{const a=create("a",r.snapshotId);a.href=snapshotLink(r.snapshotId);if(r.snapshotId===input.snapshot)a.setAttribute("aria-current","page");return [a,r.publishedAt,r.coverage.status,r.coverage.sources.length];});
 const alt=table(["Snapshot","Published","Declared-source coverage","Declared source scopes"],rows);alt.tabIndex=0;alt.setAttribute("role","region");alt.setAttribute("aria-label","Published snapshot table (scrollable)");$("api-history-rows").replaceChildren(alt);
 for(const w of page.warnings)$("api-history-rows").append(create("p",w.code+": "+w.message,"notice"));
 nextHistory=nextSnapshotQuery(input,page);$("api-history-next").hidden=nextHistory===null;
}
async function showSnapshotHistory(input){
 snapshotHistoryRequest?.abort();const token=++snapshotHistoryToken;snapshotHistoryRequest=new AbortController();nextHistory=null;
 $("api-history-next").hidden=true;$("api-history-rows").replaceChildren();$("api-history-status").textContent="Loading pinned publication chain…";
 const result=await getSnapshots(fetch,input,{signal:snapshotHistoryRequest.signal});if(token!==snapshotHistoryToken)return;
 if(result.kind!=="snapshots"){$("api-history-status").textContent="Pinned publication chain unavailable ("+(result.status??result.reason)+"). No fixture fallback.";return;}
 displaySnapshotPage(input,result.value);
}
$("api-history-next").addEventListener("click",()=>{if(nextHistory)showSnapshotHistory(nextHistory);});
async function renderCurrent(mode){
 resetApiHistory();resetSourceList();resetPackages();currentRequest?.abort();const token=++currentToken;
 $("api-data").hidden=true;$("api-sources").replaceChildren();$("api-meta").replaceChildren();
 $("api-status").textContent=mode==="invalid"?"Invalid data mode. Select API or fixture explicitly.":"Loading current published snapshot…";
 $("api-retry").disabled=mode==="invalid";
 if(mode==="invalid")return;
 const isSearch=new URLSearchParams(location.search).get("view")==="search";
 const bookmark=isSearch?readSearchLink(location.search):null;
 if(isSearch&&!bookmark){$("api-status").textContent="Invalid pinned search. No fallback.";return;}
 currentRequest=new AbortController();
 const result=await getSnapshotSelection(fetch,location.search,{signal:currentRequest.signal});
 if(token!==currentToken)return;
 if(result.kind!=="selection"){$("api-status").textContent="Selected snapshot API unavailable ("+(result.status??result.reason)+"). No fixture fallback.";return;}
 const {snapshotId,coverage,warnings,item}=result.value;
 const historyInput=Object.freeze({snapshot:snapshotId,limit:25,cursor:null});$("api-snapshot-history").hidden=false;if(result.history)displaySnapshotPage(historyInput,result.history);else showSnapshotHistory(historyInput);
 pinnedSnapshot=snapshotId;$("api-search-area").hidden=false;$("api-source-list").hidden=false;showSources(Object.freeze({snapshot:snapshotId,limit:25,cursor:null}));
 const form=$("api-package-form");form.reset();
 if(bookmark){
  for(const k of ["query","provider","registry","name","sort","limit"])form.elements.namedItem(k).value=bookmark[k];
  showPackages(bookmark);
 }
 $("api-status").textContent="Snapshot "+snapshotId+" · "+coverage.status+" coverage (declared sources only)";
 $("api-data").hidden=false;
 const h=create("h2","Declared source coverage");
 $("api-sources").append(h,table(["Source","Provider / registry","Current","History","Target","Requested scope","Actual scope","Observed records"],coverage.sources.map(s=>[s.sourceId,s.provider+" / "+s.registry,s.current,s.history,s.target,s.requestedScope,s.actualScope,s.observedRecordCount])));
 $("api-meta").append(create("h2","Snapshot metadata"),table(["Field","Value"],[["Snapshot",snapshotId],["Published",item.publishedAt],["Coverage",coverage.status]]));
 for(const warning of warnings)$("api-meta").append(create("p",warning.code+": "+warning.message,"notice"));
}
$("api-retry").addEventListener("click",()=>renderCurrent(modeOf(location.search)));
let releaseRequest,releaseToken=0,nextRelease=null;
function resetReleases(){
 releaseRequest?.abort();++releaseToken;nextRelease=null;
 $("api-releases").hidden=true;$("api-release-next").hidden=true;$("api-release-rows").replaceChildren();$("api-release-status").textContent="";
}
async function showReleases(input){
 releaseRequest?.abort();const token=++releaseToken;releaseRequest=new AbortController();nextRelease=null;
 $("api-release-next").hidden=true;$("api-release-rows").replaceChildren();$("api-release-status").textContent="Loading pinned release records…";
 const result=await getReleases(fetch,input,{signal:releaseRequest.signal});
 if(token!==releaseToken)return;
 if(result.kind!=="releases"){$("api-release-status").textContent="Pinned releases unavailable ("+(result.status??result.reason)+"). No snapshot substitution or fixture fallback.";return;}
 const page=result.value;
 $("api-release-status").textContent="Snapshot "+page.snapshotId+" · "+page.coverage.status+" coverage · "+page.items.length+" release records on this page (stable release ID order, not version ranking).";
 if(!page.items.length)$("api-release-rows").append(create("p","No release rows returned in the selected scope. Incomplete coverage does not establish absence.","notice"));
 else{
   const value=v=>v===null?"Unknown":typeof v==="string"?v:JSON.stringify(v);
   const rows=page.items.map(r=>{const link=releaseDetailLink({snapshot:page.snapshotId,packageId:r.packageId,releaseId:r.releaseId});const id=link?create("a",r.releaseId):r.releaseId;if(link)id.href=link;return [id,r.coordinate.version,r.coordinate.versionScheme,r.coordinate.revision===null?"Unknown":value(r.coordinate.revision),value(r.coordinate.variant),r.availability,r.capability.kind,value(r.yanked),r.provenance.map(p=>p.sourceId+" / "+(p.checkpoint??"Unknown checkpoint")+" / "+(p.publicLocator??"Unknown locator")).join("; ")||"No provenance entries returned"];});
   const alternative=table(["Release ID","Version","Scheme","Revision","Variant","Availability","Capability","Yanked","Provenance"],rows);
   alternative.tabIndex=0;alternative.setAttribute("role","region");alternative.setAttribute("aria-label","Release records table (scrollable)");$("api-release-rows").append(alternative);
 }
 for(const w of page.warnings)$("api-release-rows").append(create("p",w.code+": "+w.message,"notice"));
 nextRelease=nextReleaseQuery(input,page);$("api-release-next").hidden=nextRelease===null;
}
$("api-release-next").addEventListener("click",()=>{if(nextRelease)showReleases(nextRelease);});
let dependentRequest,dependentToken=0,selectedDependentTarget=null,nextDependent=null;
function resetDependents(){
 dependentRequest?.abort();++dependentToken;selectedDependentTarget=null;nextDependent=null;
 $("api-dependents").hidden=true;$("api-dependent-next").hidden=true;$("api-dependent-status").textContent="";$("api-dependent-rows").replaceChildren();
}
async function showDependents(input){
 dependentRequest?.abort();const token=++dependentToken;dependentRequest=new AbortController();nextDependent=null;
 $("api-dependent-next").hidden=true;$("api-dependent-rows").replaceChildren();$("api-dependent-status").textContent="Loading pinned source-asserted dependents…";
 const result=await getDependents(fetch,input,{signal:dependentRequest.signal});
 if(token!==dependentToken)return;
 if(result.kind!=="dependents"){$("api-dependent-status").textContent="Dependent observations unavailable ("+(result.status??result.reason)+"). No fixture fallback or change of pin.";return;}
 const page=result.value,format=v=>v===null||v===undefined?"Unknown":typeof v==="string"?v:JSON.stringify(v);
 $("api-dependent-status").textContent="Snapshot "+page.snapshotId+" · "+page.coverage.status+" source coverage · "+page.items.length+" dependent records on this page. Dependency completeness not established.";
 for(const w of page.warnings)$("api-dependent-rows").append(create("p",w.code+": "+w.message,"notice"));
 if(!page.items.length)$("api-dependent-rows").append(create("p","No explicit matching source assertions returned. This is not evidence of no dependents.","notice"));
 else{
  const rows=page.items.map(r=>[r.ownerReleaseId,r.recordId,r.raw.sourceTargetPackageId,r.name,r.provider,r.registry,r.role,r.versionExpression,format(r.condition),format(r.raw.groupKind),format(r.raw.sourceId),format(r.raw.checkpoint),r.raw.sourceTargetState,r.unresolved===null?"Unknown":r.unresolved?"Unresolved":"Not marked unresolved; not resolved",format(r.raw)]);
  const alt=table(["Owner release","Record","Asserted target package ID","Target name","Provider","Registry","Role","Constraint","Condition","Group","Source","Checkpoint","Asserted target state","Resolution observation","Raw observation"],rows);
  alt.tabIndex=0;alt.setAttribute("role","region");alt.setAttribute("aria-label","Source-asserted dependents table (scrollable)");$("api-dependent-rows").append(alt);
 }
 nextDependent=nextDependentQuery(input,page);$("api-dependent-next").hidden=nextDependent===null;
}
$("api-dependent-form").addEventListener("submit",event=>{event.preventDefault();if(selectedDependentTarget)showDependents(Object.freeze({...selectedDependentTarget,limit:25,cursor:null,role:event.currentTarget.elements.role.value}));});
$("api-dependent-next").addEventListener("click",()=>{if(nextDependent)showDependents(nextDependent);});
let detailRequest,detailToken=0;
async function renderApiDetail(){
 resetDependents();resetReleases();detailRequest?.abort();const token=++detailToken;
 $("api-detail-result").hidden=true;$("api-detail-summary").replaceChildren();$("api-detail-coverage").replaceChildren();
 const input=readPackageDetail(location.search);
 $("api-detail-retry").disabled=input===null;
 if(!input){$("api-detail-status").textContent="Invalid pinned package route. Select a package explicitly.";return;}
 $("api-detail-status").textContent="Loading pinned package summary…";
 detailRequest=new AbortController();const result=await getPackageDetail(fetch,input,{signal:detailRequest.signal});
 if(token!==detailToken)return;
 if(result.kind!=="detail"){
   const status=result.status;
   $("api-detail-status").textContent=(status===422&&result.code==="package-coverage-unknown"?"Package observation unknown in the selected scope.":status===404&&result.code==="package-not-observed"?"Package absent in the known selected scope.":(status===404&&result.code==="snapshot-not-found")||status===410?"Selected snapshot no longer available.":"Pinned package unavailable ("+(status??result.reason)+").")+" No current snapshot substitution or fixture fallback.";
   return;
 }
 const {item,snapshotId,coverage,warnings}=result.value;
 $("api-detail-status").textContent="Snapshot "+snapshotId+" · "+coverage.status+" coverage (declared sources only)";
 $("api-detail-result").hidden=false;
 $("api-detail-summary").append(create("h2",item.coordinate.name),create("p",item.coordinate.provider+" / "+item.coordinate.registry+" · "+item.packageId,"coord"),create("p",item.description??"Description unknown"),create("p","Package coverage: "+item.coverage,"meta"),create("p","Target compatibility, license, dependencies and installability are not established by this package summary.","notice"));
 for(const w of warnings)$("api-detail-summary").append(create("p",w.code+": "+w.message,"notice"));
 $("api-detail-coverage").append(create("h2","Source coverage"),table(["Source","Current","History","Target"],coverage.sources.map(s=>[s.sourceId,s.current,s.history,s.target])));
 $("api-releases").hidden=false;showReleases(Object.freeze({...input,limit:25,cursor:null}));
 selectedDependentTarget=Object.freeze({...input});$("api-dependent-role").value="";$("api-dependents").hidden=false;showDependents(Object.freeze({...input,limit:25,cursor:null,role:""}));
}
$("api-detail-retry").addEventListener("click",renderApiDetail);
let dependencyRequest,dependencyToken=0,selectedDependencyOwner=null,nextDependency=null;
function resetDependencies(){
 dependencyRequest?.abort();++dependencyToken;selectedDependencyOwner=null;nextDependency=null;
 $("api-dependencies").hidden=true;$("api-dependency-next").hidden=true;$("api-dependency-status").textContent="";$("api-dependency-rows").replaceChildren();
}
async function showDependencies(input){
 dependencyRequest?.abort();const token=++dependencyToken;dependencyRequest=new AbortController();nextDependency=null;
 $("api-dependency-next").hidden=true;$("api-dependency-rows").replaceChildren();$("api-dependency-status").textContent="Loading pinned direct dependency facts…";
 const result=await getDependencies(fetch,input,{signal:dependencyRequest.signal});
 if(token!==dependencyToken)return;
 if(result.kind!=="dependencies"){$("api-dependency-status").textContent="Dependency observations unavailable ("+(result.status??result.reason)+"). No fixture fallback or change of pin.";return;}
 const page=result.value,format=v=>v===null||v===undefined?"Unknown":typeof v==="string"?v:JSON.stringify(v);
 $("api-dependency-status").textContent="Snapshot "+page.snapshotId+" · "+page.coverage.status+" source coverage · "+page.items.length+" direct records on this page. Dependency completeness not established.";
 for(const w of page.warnings)$("api-dependency-rows").append(create("p",w.code+": "+w.message,"notice"));
 if(!page.items.length)$("api-dependency-rows").append(create("p","No recorded assertions returned. This is not evidence of no dependencies.","notice"));
 else{
  const rows=page.items.map(r=>[r.recordId,r.name,r.provider,r.registry,r.role,r.versionExpression,format(r.condition),format(r.raw?.groupKind),format(r.raw?.clauseOrdinal),format(r.raw?.memberOrdinal),format(r.raw?.sourceId),format(r.raw?.checkpoint),format(r.raw?.sourceTargetState),format(r.raw?.sourceTargetPackageId),r.unresolved===null?"Unknown":r.unresolved?"Unresolved":"Not marked unresolved; not resolved",format(r.raw)]);
  const alt=table(["Record","Target name","Provider","Registry","Role","Constraint","Condition","Group","Clause","Member","Source","Checkpoint","Asserted target state","Asserted package ID","Resolution observation","Raw observation"],rows);
  alt.tabIndex=0;alt.setAttribute("role","region");alt.setAttribute("aria-label","Direct dependencies table (scrollable)");$("api-dependency-rows").append(alt);
 }
 nextDependency=nextDependencyQuery(input,page);$("api-dependency-next").hidden=nextDependency===null;
}
$("api-dependency-form").addEventListener("submit",event=>{event.preventDefault();if(selectedDependencyOwner)showDependencies(Object.freeze({...selectedDependencyOwner,limit:25,cursor:null,role:event.currentTarget.elements.role.value}));});
$("api-dependency-next").addEventListener("click",()=>{if(nextDependency)showDependencies(nextDependency);});
let releaseDetailRequest,releaseDetailToken=0;
async function renderReleaseDetail(){
 resetDependencies();releaseDetailRequest?.abort();const token=++releaseDetailToken;
 $("api-release-detail-data").replaceChildren();$("api-release-detail-back").hidden=true;
 const input=readReleaseDetail(location.search);
 $("api-release-detail-retry").disabled=input===null;
 if(!input){$("api-release-detail-status").textContent="Invalid pinned release route.";return;}
 $("api-release-detail-back").hidden=false;$("api-release-detail-back").href=packageDetailLink({snapshot:input.snapshot,packageId:input.packageId});
 $("api-release-detail-status").textContent="Loading pinned release record…";
 releaseDetailRequest=new AbortController();const result=await getReleaseDetail(fetch,input,{signal:releaseDetailRequest.signal});
 if(token!==releaseDetailToken)return;
 if(result.kind!=="release"){
 const status=result.status;
 $("api-release-detail-status").textContent=(status===422&&result.code==="release-coverage-unknown"?"Release observation unknown in selected scope.":status===404&&result.code==="release-not-observed"?"Release absent in known selected scope.":status===404&&result.code==="snapshot-not-found"?"Selected snapshot unavailable.":"Release unavailable ("+(status??result.reason)+").")+" No current snapshot substitution or fixture fallback.";return;
 }
 const {item,snapshotId,coverage,warnings}=result.value,v=item.coordinate,json=v=>v===null?"Unknown":typeof v==="string"?v:JSON.stringify(v);
 $("api-release-detail-status").textContent="Snapshot "+snapshotId+" · "+coverage.status+" coverage";
 const content=$("api-release-detail-data");
 content.append(create("h2",v.name+" "+v.version),table(["Field","Value"],[["Release ID",item.releaseId],["Package ID",item.packageId],["Provider",v.provider],["Registry",v.registry],["Version scheme",v.versionScheme],["Revision",json(v.revision)],["Variant",json(v.variant)],["Availability",item.availability],["Yanked",json(item.yanked)],["Capability",item.capability.kind],["Consumption allowed",json(item.capability.consumptionAllowed)]]),create("h3","Provenance"),table(["Source","Checkpoint","Locator"],item.provenance.map(p=>[p.sourceId,p.checkpoint,p.publicLocator])),create("p","Metadata only; no artifact payload, compatible installation or download is established by this view.","notice"));
 for(const w of warnings)content.append(create("p",w.code+": "+w.message,"notice"));
 selectedDependencyOwner=Object.freeze({...input});$("api-dependency-role").value="";$("api-dependencies").hidden=false;showDependencies(Object.freeze({...input,limit:25,cursor:null,role:""}));
}
$("api-release-detail-retry").addEventListener("click",renderReleaseDetail);
let sourceDetailRequest,sourceDetailToken=0;
async function renderSourceDetail(){
 sourceDetailRequest?.abort();const token=++sourceDetailToken;
 $("api-source-detail-data").replaceChildren();const input=readSourceDetail(location.search);
 $("api-source-retry").disabled=input===null;
 if(!input){$("api-source-detail-status").textContent="Invalid pinned source route.";return;}
 $("api-source-detail-status").textContent="Loading pinned source scope…";
 sourceDetailRequest=new AbortController();const result=await getSourceDetail(fetch,input,{signal:sourceDetailRequest.signal});if(token!==sourceDetailToken)return;
 if(result.kind!=="source"){$("api-source-detail-status").textContent=(result.status===404&&result.code==="source-not-declared"?"Source not declared in selected snapshot.":result.status===404&&result.code==="snapshot-not-found"?"Selected snapshot unavailable.":"Source scope unavailable ("+(result.status??result.reason)+").")+" No snapshot substitution or fixture fallback.";return;}
 const {item,snapshotId,coverage,warnings}=result.value,c=item.coverage,p=item.provenance;
 $("api-source-detail-status").textContent="Snapshot "+snapshotId+" · "+coverage.status+" declared-source coverage only";
 $("api-source-detail-data").append(create("h2",c.provider+" / "+c.registry),table(["Field","Value"],[["Source ID",c.sourceId],["Current",c.current],["History",c.history],["Target",c.target],["Requested scope",c.requestedScope],["Actual scope",c.actualScope],["Observed records",c.observedRecordCount],["Checkpoint",p.checkpoint],["Public locator",p.publicLocator]]));
 for(const w of warnings)$("api-source-detail-data").append(create("p",w.code+": "+w.message,"notice"));
}
$("api-source-retry").addEventListener("click",renderSourceDetail);
function render(){
 const mode=modeOf(location.search),api=mode!=="fixture";
 const apiDetail=mode==="api"&&new URLSearchParams(location.search).get("view")==="package";
 const apiRelease=mode==="api"&&new URLSearchParams(location.search).get("view")==="release";
 const apiSource=mode==="api"&&new URLSearchParams(location.search).get("view")==="source";
 $("api-source-detail").hidden=!apiSource;
 $("api-current").hidden=!api||apiDetail||apiRelease||apiSource;$("api-package-detail").hidden=!apiDetail;$("api-release-detail").hidden=!apiRelease;
 for(const id of ["fixture-header","fixture-banner","fixture-footer","sources","about"])$(id).hidden=api;
 if(api){++historyRequest;for(const id of ["home","results","package-detail","history"])$(id).hidden=true;if(apiSource){resetApiHistory();resetSourceList();resetPackages();resetDependents();resetReleases();resetDependencies();currentRequest?.abort();++currentToken;detailRequest?.abort();++detailToken;releaseDetailRequest?.abort();++releaseDetailToken;renderSourceDetail();return;}sourceDetailRequest?.abort();++sourceDetailToken;if(apiRelease){resetApiHistory();resetSourceList();resetPackages();resetDependents();resetReleases();currentRequest?.abort();++currentToken;detailRequest?.abort();++detailToken;renderReleaseDetail();}else{resetDependencies();releaseDetailRequest?.abort();++releaseDetailToken;if(apiDetail){resetApiHistory();resetSourceList();resetPackages();currentRequest?.abort();++currentToken;renderApiDetail();}else{resetDependents();resetReleases();detailRequest?.abort();++detailToken;renderCurrent(mode);}}return;}
 sourceDetailRequest?.abort();++sourceDetailToken;resetApiHistory();resetSourceList();resetDependencies();releaseDetailRequest?.abort();++releaseDetailToken;resetDependents();resetReleases();detailRequest?.abort();++detailToken;
 resetPackages();currentRequest?.abort();++currentToken;
 const showingHistory=new URLSearchParams(location.search).get("view")==="history";
 $("history").hidden=!showingHistory;
 if(showingHistory){$("home").hidden=true;$("results").hidden=true;$("package-detail").hidden=true;renderHistory();return;}
 ++historyRequest;
  const showingDetail=state.view==="package";$("package-detail").hidden=!showingDetail;
  if(showingDetail){$("home").hidden=true;$("results").hidden=true;renderDetail();return;}
  const result=query(state),showingResults=state.view==="results"||result.kind==="error";
  $("home").hidden=showingResults;$("results").hidden=!showingResults;
  for(const form of document.querySelectorAll("[data-search]"))form.elements.q.value=state.q;
  for(const field of ["provider","capability","target","sort"])$(field).value=state[field];
  $("home-list").replaceChildren(...catalog.packages.slice(0,3).map(rowView));
  $("result-list").replaceChildren(...result.items.map(rowView));
  $("result-list").hidden=result.kind!=="results";$("empty-state").hidden=result.kind!=="empty";$("error-state").hidden=result.kind!=="error";$("coverage").hidden=result.kind==="error";
  $("result-heading").textContent=state.q?"Results for “"+state.q+"”":"Packages";
  $("result-count").textContent=result.kind==="error"?"Query could not be completed":result.items.length+" fixture result"+(result.items.length===1?"":"s");
  if(result.kind==="error")$("error-detail").textContent=result.field==="snapshot"?"That snapshot is not available locally. Select the available fixture explicitly.":"The "+result.field+" filter is invalid. Change it or reset to the local fixture.";
}
for(const form of document.querySelectorAll("[data-search]"))form.addEventListener("submit",event=>{event.preventDefault();navigate({...((new URLSearchParams(location.search).get("view")==="history")?defaultState:state),q:form.elements.q.value.trim(),view:"results"});$("result-heading").focus();});
for(const field of ["provider","capability","target","sort"])$(field).addEventListener("change",()=>navigate({...state,[field]:$(field).value,view:"results"}));
$("clear").addEventListener("click",()=>navigate({...state,provider:"",capability:"",target:"",sort:"relevance",view:"results"}));
const reset=()=>navigate({...defaultState,view:"results"});
$("reset-empty").addEventListener("click",reset);$("reset-error").addEventListener("click",reset);
$("source-list").replaceChildren(...catalog.providers.map(source=>{const link=create("a");link.href=toSearch({...defaultState,provider:source.id,view:"results"});link.append(create("span",source.label),create("small",source.coverage+" fixture coverage"));return link;}));
window.addEventListener("popstate",()=>{state=readState(location.search);render();});
document.addEventListener("keydown",event=>{if(modeOf(location.search)==="fixture"&&event.key==="/"&&!event.ctrlKey&&!event.metaKey&&!event.altKey&&!["INPUT","TEXTAREA","SELECT"].includes(document.activeElement?.tagName)&&!document.activeElement?.isContentEditable){event.preventDefault();$("top-q").focus();}});
render();
