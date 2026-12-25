// A bookmark is a public page URL, not an API URL. Both share the typed inputs.
import {packageQuery} from "./current-api.mjs";
const keys=new Set(["mode","view","snapshot","query","provider","registry","name","sort","limit","cursor"]);
export function searchLink(input){
 const route=packageQuery(input);if(!route)return null;
 const query=route.slice(route.indexOf("?")+1);
 return "?mode=api&view=search&"+query;
}
export function readSearchLink(search){
 const p=new URLSearchParams(search);
 if(p.get("mode")!=="api"||p.get("view")!=="search"||!p.get("snapshot"))return null;
 if([...p].some(([k,v])=>!keys.has(k)||p.getAll(k).length!==1||/[\u0000-\u001f\u007f]/u.test(v)))return null;
 if(p.has("limit")&&!/^(?:[1-9][0-9]?|100)$/.test(p.get("limit")))return null;
 const value=Object.freeze({snapshot:p.get("snapshot"),query:p.get("query")??"",provider:p.get("provider")??"",registry:p.get("registry")??"",name:p.get("name")??"",sort:p.get("sort")??"relevance",limit:Number(p.get("limit")??25),cursor:p.get("cursor")});
 return packageQuery(value)?value:null;
}
