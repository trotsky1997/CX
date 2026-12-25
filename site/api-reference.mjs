// SPDX-License-Identifier: Apache-2.0
// Standalone renderer for trusted cx-public-symbol-index/1 artifacts.
import fs from "node:fs"
import path from "node:path"
import {fileURLToPath, pathToFileURL} from "node:url"

const escape = value => String(value).replaceAll("&","&amp;").replaceAll("<","&lt;")
  .replaceAll(">","&gt;").replaceAll('"',"&quot;").replaceAll("'","&#39;")
const ensure = (condition,message) => {if (!condition) throw Error(message)}
const text = (value,field) => {
  ensure(typeof value === "string" && value.trim().length>0,"Invalid "+field)
  return value
}
const array = (value,field) => {ensure(Array.isArray(value),"Invalid "+field);return value}
const enc = s => encodeURIComponent(s)
const page = (title,body) => `<!doctype html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<meta http-equiv="Content-Security-Policy" content="default-src 'none'; style-src 'unsafe-inline'">
<title>${escape(title)} · CX Public API</title>
<style>body{font:16px/1.55 system-ui,sans-serif;max-width:74rem;margin:auto;padding:1.5rem;color:#252a30}a{color:#b73b00}pre{background:#f2f2f4;padding:1rem;white-space:pre-wrap;overflow-wrap:anywhere}code{overflow-wrap:anywhere}article{border-top:1px solid #ddd;padding:1rem 0;scroll-margin:1rem}article:target{outline:2px solid #b73b00}p.meta{color:#5c6066;overflow-wrap:anywhere}nav{margin-bottom:1.5rem}li{margin:.4rem 0}</style>
</head><body><main>${body}</main></body></html>\n`
const safeHref = value => {
  if (value === null) return null
  const url = new URL(text(value,"source URL"))
  ensure(url.protocol === "https:" && !url.username && !url.password,"Invalid source URL")
  return value
}
const sourceBase = value => {
  if (value===null) return null
  const raw=text(value,"source base")
  ensure(raw.startsWith("https://") && !/[\s\x00-\x1f\x7f\\]/.test(raw) &&
    !raw.includes("?") && !raw.includes("#") && !raw.endsWith("/"),"Invalid source base")
  const url=new URL(raw)
  ensure(url.protocol==="https:" && !!url.hostname && !url.username && !url.password &&
    !url.search && !url.hash,"Invalid source base")
  return raw
}
// Python urllib.parse.quote(path, safe="/") escapes these punctuation
// characters, unlike encodeURIComponent. Encode the reported path once.
const encodeSourcePath = value => value.split("/").map(part=>enc(part).replace(/[!'()*]/g,
  ch=>"%"+ch.charCodeAt(0).toString(16).toUpperCase())).join("/")
const source = (record, base) => {
  ensure(record !== null && typeof record === "object","Missing source coordinate")
  if (record.status === "unknown") {
    ensure(record.path===null && record.line===null && record.url===null,"Inconsistent unknown coordinate")
    return {path:null,line:null,url:null,status:"unknown"}
  }
  ensure(record.status === "reported","Invalid source status")
  const p=text(record.path,"source path")
  ensure(!p.startsWith("/") && !p.includes("\\") && !p.includes(":") &&
    !/[\x00-\x1f\x7f]/.test(p) &&
    !p.split("/").some(part=>!part||part==="."||part===".."),"Invalid source path")
  ensure(Number.isSafeInteger(record.line) && record.line>0,"Invalid source line")
  const href=safeHref(record.url)
  const expected=base===null?null:base+"/"+encodeSourcePath(p)+"#L"+record.line
  ensure(href===expected,"Source URL disagrees with reported coordinate")
  return {path:p,line:record.line,url:href,status:"reported"}
}
const optional = (value,name) => value===null?null:text(value,name)
const displaySource = record => {
  if (record.status==="unknown") return "Source location unknown"
  const label=`${escape(record.path)}:${record.line}`
  return record.url===null ? label : `<a href="${escape(record.url)}">${label}</a>`
}
const metadata = (pkg,target) => `<p class="meta">Package ${escape(pkg.name)} · Version ${escape(pkg.version)} · Target ${escape(target)}</p>`

export function renderPublicReference(index) {
  ensure(index && index.format==="cx-public-symbol-index/1" &&
    index.provenance?.analysis==="clang-ast" && index.provenance.private===false,
    "Public compiler index required")
  const target=text(index.provenance.target,"target")
  const compilerVersion=text(index.provenance.compilerVersion,"compiler version")
  const base=sourceBase(index.provenance.sourceBase)
  const files=new Map(), search=[], packages=[], allAnchors=new Set(), packageIds=new Set()
  let home="<h1>Public API reference</h1>"+
    `<p class="meta">Target ${escape(target)} · Compiler ${escape(compilerVersion)}</p>`+
    "<p>Only declarations present in the supplied public compiler index are shown.</p>"
  for (const [pi,p] of array(index.packages,"packages").entries()) {
    const pkg={id:text(p.id,"package id"),name:text(p.name,"package name"),version:text(p.version,"package version"),modules:[]}
    ensure(!packageIds.has(pkg.id),"Duplicate package");packageIds.add(pkg.id)
    home+=`<h2>${escape(pkg.name)} <small>${escape(pkg.version)}</small></h2><ul>`
    const moduleNames=new Set()
    for (const [mi,m] of array(p.modules,"modules").entries()) {
      const module={name:text(m.name,"module name"),status:text(m.status,"module status"),symbols:[],
        href:`p${pi}-m${mi}.html`}
      ensure(!moduleNames.has(module.name),"Duplicate module");moduleNames.add(module.name)
      ensure(["observed","no-symbols-emitted"].includes(module.status),"Invalid module status")
      const scope={packageId:pkg.id,package:pkg.name,version:pkg.version,module:module.name,target}
      const moduleTitle=escape(module.name)
      home+=`<li><a href="${module.href}"><code>${moduleTitle}</code></a></li>`
      let moduleBody=`<nav><a href="index.html">Packages</a></nav><h1><code>${moduleTitle}</code></h1>${metadata(pkg,target)}<ul>`
      search.push({...scope,kind:"module",title:module.name,href:module.href})
      const names=new Set()
      for (const [si,s] of array(m.symbols,"symbols").entries()) {
        const symbol={qualified:text(s.qualified,"qualified symbol"),overloads:[],
          href:`p${pi}-m${mi}-s${si}.html`}
        ensure(!names.has(symbol.qualified),"Duplicate symbol");names.add(symbol.qualified)
        moduleBody+=`<li><a href="${symbol.href}"><code>${escape(symbol.qualified)}</code></a></li>`
        let symbolBody=`<nav><a href="index.html">Packages</a> / <a href="${module.href}">${moduleTitle}</a></nav><h1><code>${escape(symbol.qualified)}</code></h1>${metadata(pkg,target)}`
        const ids=new Set()
        for (const o of array(s.overloads,"overloads")) {
          const overload={usr:text(o.usr,"USR"),anchor:text(o.anchor,"anchor"),kind:text(o.kind,"kind"),
            signature:optional(o.signature,"signature"),type:optional(o.type,"type"),
            comment:optional(o.comment,"comment"),source:source(o.source,base)}
          ensure(!ids.has(overload.usr) && !allAnchors.has(overload.anchor) &&
            !/[\p{White_Space}\uFEFF\x00-\x1f\x7f]/u.test(overload.anchor),"Duplicate or invalid overload identity")
          ids.add(overload.usr);allAnchors.add(overload.anchor)
          const fragment=enc(overload.anchor)
          const href=symbol.href+"#"+fragment
          symbolBody+=`<article id="${escape(overload.anchor)}"><h2>${escape(overload.kind)} <a href="#${escape(fragment)}" aria-label="Link to overload">#</a></h2>
<pre><code>${escape(overload.signature ?? "Signature unknown")}</code></pre>
<p>Type: <code>${escape(overload.type ?? "Unknown")}</code></p>
<p>${escape(overload.comment ?? "")}</p><p>${displaySource(overload.source)}</p></article>`
          symbol.overloads.push(overload)
          search.push({...scope,kind:"overload",title:symbol.qualified,href,anchor:overload.anchor,
            usr:overload.usr,signature:overload.signature,type:overload.type,source:overload.source})
        }
        ensure(symbol.overloads.length>0,"Empty symbol overload group")
        search.push({...scope,kind:"symbol",title:symbol.qualified,href:symbol.href})
        module.symbols.push(symbol)
        files.set(symbol.href,page(symbol.qualified,symbolBody))
      }
      ensure((module.status==="observed")===(module.symbols.length>0),"Inconsistent module status")
      moduleBody+="</ul>"
      if (!module.symbols.length) moduleBody+="<p>No symbols emitted by the producer for this module; its public API completeness is unknown.</p>"
      files.set(module.href,page(module.name,moduleBody))
      pkg.modules.push(module)
    }
    home+="</ul>"
    packages.push(pkg)
  }
  files.set("index.html",page("Reference",home))
  const json=value=>JSON.stringify(value,null,2)+"\n"
  files.set("reference.json",json({format:"cx-public-reference-view/1",
    provenance:{analysis:"clang-ast",private:false,target,compilerVersion,sourceBase:base},packages}))
  files.set("search.json",json({format:"cx-public-reference-search/1",target,compilerVersion,sourceBase:base,entries:search}))
  return files
}

function main(args) {
  ensure(args.length===2,"Usage: node api-reference.mjs PUBLIC_INDEX_JSON NEW_OUTPUT_DIRECTORY")
  const index=JSON.parse(fs.readFileSync(args[0],"utf8"))
  const files=renderPublicReference(index)
  // The standalone CLI owns only a newly created output directory.
  fs.mkdirSync(args[1])
  for (const [name,body] of files) fs.writeFileSync(path.join(args[1],name),body,{flag:"wx"})
}
if (process.argv[1] && pathToFileURL(path.resolve(process.argv[1])).href===import.meta.url) {
  try {main(process.argv.slice(2))} catch(e) {console.error("api-reference:",e.message); process.exitCode=1}
}
