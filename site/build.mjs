import fs from "node:fs"
import path from "node:path"
import {fileURLToPath} from "node:url"
import {Marked} from "marked"
import hljs from "highlight.js"
import {logo,icon} from "./media.mjs"
import {home} from "./home.mjs"
import {manualLanguages} from "./manual-navigation.mjs"

process.chdir(path.dirname(fileURLToPath(import.meta.url)))
const read=p=>fs.readFileSync(p,"utf8")
const project=JSON.parse(read("project.json"))
const {name,origin,repo,peer,peerUrl}=project
const config=JSON.parse(read("../manual/docs.json"))
const languages=manualLanguages(config)
const escape=s=>s.replaceAll("&","&amp;").replaceAll("<","&lt;").replaceAll(">","&gt;").replaceAll('"',"&quot;")
if (config.name!==name || !origin.endsWith("/")) throw Error("project and manual disagree")
if (fs.existsSync("dist") && fs.lstatSync("dist").isSymbolicLink()) throw Error("linked destination")
fs.mkdirSync("dist",{recursive:true})
fs.cpSync("assets","dist/assets",{recursive:true})
for(const file of ["app.js","style.css"])fs.copyFileSync(file,"dist/"+file)
fs.copyFileSync("../manual/brand.svg","dist/brand.svg")
fs.writeFileSync("dist/.nojekyll","")
// Keep the public bootstrap scripts and release records tied to this source
// revision. Preview and fixed-version records are checked into install/releases.
for(const file of ["install.sh","install.ps1"])
  fs.copyFileSync("../install/"+file,"dist/"+file)
if(fs.existsSync("../install/releases"))
  fs.cpSync("../install/releases","dist/releases",{recursive:true})
const pages=[], output=new Map()
const route=(id,zh)=>(zh?"zh/":"")+(id?"guide/"+(id==="index"?"":id+"/"):"")
const groups=languages.map(lang=>{
  const zh=lang.language==="zh-CN"
  return lang.groups.map(g=>({title:g.group,pages:g.pages.map(file=>{
    if(!/^(zh\/)?[a-z0-9-]+$/.test(file))throw Error(file)
    const doc=read("../manual/"+file+".mdx").replaceAll("\r\n","\n")
    const parts=doc.match(/^---\ntitle: (.+)\ndescription: (.+)\n---\n([\s\S]+)$/)
    if(!parts)throw Error(file+" needs title and description")
    const id=file.split("/").at(-1)
    const docPage={id,file,zh,path:route(id,zh),title:JSON.parse(parts[1]),desc:JSON.parse(parts[2]),body:parts[3],group:g.group}
    pages.push(docPage)
    return docPage
  })}))
})
// A second navigation axis groups existing chapters by reader intent. Old
// chapter routes remain canonical; these are curated language-local indexes.
const sections=[
  {id:"docs",title:["Docs","文档"],desc:["Understand the toolchain and its concepts.","了解工具链及其核心概念。"]},
  {id:"guides",title:["Guides","教程"],desc:["Follow practical workflows from setup to delivery.","从安装到交付，按实际流程开始操作。"]},
  {id:"reference",title:["Reference","参考"],desc:["Look up available commands, capabilities and constraints.","查询命令、能力与限制。"]}
]
for(const p of pages)p.section=sections.find(s=>project.manualSections?.[s.id]?.includes(p.id))?.id||"docs"
const sectionRoute=(id,zh)=>(zh?"zh/":"")+id+"/"
const urls=new Map(pages.map(p=>["/"+p.file,p.path]))
urls.set("/",route("index",false))
urls.set("/zh",route("index",true))
if(urls.size!==pages.length+2)throw Error("Duplicate page")
const searchPages=pages.map(({zh,title,desc,path,group,section,body})=>({zh,title,desc,path,group,section,sectionTitle:sections.find(s=>s.id===section).title[+zh],
  text:body.replace(/\]\([^)]+\)/g,"]").replace(/\s+/g," ").slice(0,8500)}))
fs.writeFileSync("dist/search.json",JSON.stringify(searchPages))
const draw=(id,zh,page,landing)=>{
  const T=(en,cn)=>zh?cn:en
  const here=landing?sectionRoute(landing.id,zh):route(id,zh)
  const alternate=other=>landing?sectionRoute(landing.id,other):route(id,other)
  const active=landing?.id||page?.section
  const base="../".repeat(here.split("/").length-1)||"./"
  const url=slug=>base+slug
  const guide=slug=>{
    const p=pages.find(p=>p.id===slug && p.zh===zh)
    if(!p)throw Error("Missing manual page "+slug)
    return url(p.path)
  }
  const title=page?page.title+" · "+name:landing?landing.title[+zh]+" · "+name:project.title[+zh]
  const desc=page?page.desc:landing?landing.desc[+zh]:project.description[+zh]
  const lang=zh?"zh-CN":"en"
  const peerLink=peerUrl+(zh?"zh/":"")
  const current=url(route("",zh)),source=page?repo+"/blob/main/manual/"+page.file+".mdx":repo
  const code=(raw,lang,file,command=false)=>{
    const label=file||lang||""
    const txt=hljs.getLanguage(lang)?hljs.highlight(raw,{language:lang,ignoreIllegals:true}).value:escape(raw)
    const copy=`<button class="copy" type="button" aria-label="${T("Copy code","复制代码")}" title="${T("Copy code","复制代码")}">${icon("copy")}${icon("check")}</button>`
    return `<div class="code${command?' command':''}">${command?'<span class="dollar">$</span>':'<div class="file"><span>'+escape(label)+'</span>'+copy+'</div>'}<pre tabindex="0"><code>${txt}</code></pre>${command?copy:""}</div>`
  }
  const navButton=`<button class="searchBtn" data-open-search aria-label="${T('Search','搜索')}">${icon('search')}<span>${T('Search docs','搜索文档')}</span><kbd>/</kbd></button>`
  const sectionNav=sections.map(s=>`<a data-section="${s.id}" href="${url(sectionRoute(s.id,zh))}" ${active===s.id?'aria-current="'+(landing?'page':'location')+'"':""}>${s.title[+zh]}</a>`).join("")
  const header=`<header><div class="wrap bar">
    <a class="logo" aria-label="${name} ${T('home','主页')}" href="${current}">${logo(name)}</a>
    <nav id="navigation">
      <a href="${current}" ${!page&&!landing?'aria-current="page"':''}>${T('Overview','概览')}</a>
      ${sectionNav}
      <a href="${peerLink}">${peer}${icon("external")}</a>
    </nav>
    <div class="tools">${navButton}
    <a class="language" href="${url(alternate(!zh))}" lang="${T('zh-CN','en')}" hreflang="${T('zh-CN','en')}">${icon("globe")}${T("中文","EN")}</a>
    <a class="git" href="${repo}" aria-label="${name} on GitHub">${icon('github')}</a>
    <button class="menu" aria-label="${T('Menu','菜单')}" aria-controls="navigation" aria-expanded="false">${icon('menu')}${icon('close')}</button></div>
  </div></header>`
  const help=`<dialog aria-label="${T("Search the manual","搜索文档")}">
    <div class="searchField">${icon('search')}<input type="search" autocomplete="off" placeholder="${T("Search the manual","搜索文档")}" aria-label="${T('Search','搜索')}"><form method="dialog"><button type="submit" aria-label="${T('Close','关闭')}">${icon('close')}</button></form></div>
    <div class="matches" aria-live="polite"></div></dialog><div id="toast" role="status"></div>`
  const footer=`<footer><div class="wrap">
    <a class="logo" href="${current}">${logo(name)}</a><span>${project.subtitle[+zh]}</span>
    <a href="${guide('index')}">${T("Documentation","文档")}</a>
    <a href="${repo}">GitHub${icon('external')}</a>
    <a href="${peerLink}">${peer}${icon("external")}</a>
  </div></footer>`
  let inner
  if(page){
    const toc=[]
    const md=new Marked({renderer:{
      code({text,lang}) { return code(text,lang||"") },
      link(item) {
        const {href,tokens}=item
        const [pageId]=href.split("#",1)
        if(href.startsWith("/")&&!urls.has(pageId))throw Error(page.file+" bad link "+href)
        const link=href.startsWith("/")?url(urls.get(pageId))+href.slice(pageId.length):href
        if(!href.startsWith("/")&&!href.startsWith("https://")&&!href.startsWith("#"))throw Error(href)
        return `<a href="${escape(link)}">${this.parser.parseInline(tokens)}</a>`
      },
      heading({text,tokens,depth}){
        const anchor=text.toLowerCase().replace(/[^\p{Letter}\p{Number}]+/gu,"-").replace(/^-|-$/g,"")
        if(!anchor || toc.some(x=>x.anchor===anchor))throw Error(text)
        toc.push({text,anchor,depth})
        return `<h${depth} id="${anchor}">${this.parser.parseInline(tokens)}<a href="#${anchor}" class="anchor" aria-label="${T("Link to this heading","链接到该标题")}">#</a></h${depth}>`
      }
    }})
    // Accept the manual's portable CardGroup/Card MDX subset without requiring
    // a React runtime. Each authored card uses exactly a quoted title and href.
    const html=md.parse(page.body)
      .replace(/<CardGroup\s+cols=\{[12]\}>/g,'<div class="chapter-grid manual-cards">')
      .replaceAll("</CardGroup>","</div>")
      .replace(/<Card title="([^"]+)" href="([^"]+)">([^<]*)<\/Card>/g,(_,title,href,description)=>{
        const [pageId]=href.split("#",1)
        if(!href.startsWith("/")||!urls.has(pageId))throw Error(page.file+" bad card link "+href)
        const link=url(urls.get(pageId))+href.slice(pageId.length)
        return `<a class="chapter-card" href="${escape(link)}"><h3>${escape(title)} ${icon("arrow")}</h3><p>${escape(description)}</p></a>`
      }).replaceAll("<table>",'<div class="hscroll"><table>').replaceAll("</table>","</table></div>")
    const menu=groups[+zh].map(g=>({...g,pages:g.pages.filter(p=>p.section===active)})).filter(g=>g.pages.length).map(g=>`<section><strong>${g.title}</strong>${g.pages.map(p=>`<a ${p===page?'aria-current="page"':''} href="${url(p.path)}">${p.title}</a>`).join('')}</section>`).join('')
    const local=pages.filter(p=>p.zh===zh&&p.section===active)
    const at=local.indexOf(page),prev=local[at-1],next=local[at+1]
    inner=`<div class="manual wrap">
      <aside class="chapters" aria-label="${T('Manual','文档')}"><details><summary>${icon("book")}${T("All chapters","所有章节")}</summary>${menu}</details><div class="desktopchapters">${menu}</div></aside>
      <article><div class="crumb"><a href="${current}">${name}</a> / <a href="${url(sectionRoute(active,zh))}">${sections.find(s=>s.id===active).title[+zh]}</a> / ${escape(page.group)}</div>
        <h1>${escape(page.title)}</h1><p class="intro">${escape(desc)}</p>${html}
        <div class="doclinks">${prev?`<a rel="prev" href="${url(prev.path)}">${icon("left")}${prev.title}</a>`:""}${next?`<a rel="next" href="${url(next.path)}">${next.title}${icon("arrow")}</a>`:""}</div>
        <a class="source" href="${source}">${T("View this page on GitHub","在 GitHub 查看本页源码")}${icon('external')}</a>
      </article>
      <aside class="contents">${toc.length?`<strong>${T("On this page","本页内容")}</strong>`:""}${toc.map(x=>`<a href="#${x.anchor}">${escape(x.text)}</a>`).join("")}</aside>
    </div>`
  } else if(landing) {
    const cards=groups[+zh].map(g=>({...g,pages:g.pages.filter(p=>p.section===active)})).filter(g=>g.pages.length)
    inner=`<section class="wrap section-index"><div class="section-intro"><div class="crumb"><a href="${current}">${name}</a> / ${landing.title[+zh]}</div><h1>${landing.title[+zh]}</h1><p>${escape(desc)}</p></div>
    ${cards.map(g=>`<section class="chapter-group"><h2>${escape(g.title)}</h2><div class="chapter-grid">${g.pages.map(p=>`<a class="chapter-card" href="${url(p.path)}"><h3>${escape(p.title)} ${icon("arrow")}</h3><p>${escape(p.desc)}</p></a>`).join("")}</div></section>`).join("")}</section>`
  } else inner=home({name,zh,T,guide,url,code,desc,repo})
  output.set(here,`<!doctype html>
<html lang="${lang}" data-brand="${name}" data-base="${base}"><head>
<meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<title>${escape(title)}</title><meta name="description" content="${escape(desc)}">
<meta property="og:title" content="${escape(title)}"><meta property="og:type" content="website">
<meta property="og:description" content="${escape(desc)}"><meta property="og:url" content="${origin+here}">
<link rel="canonical" href="${origin+here}"><link rel="alternate" hreflang="zh-CN" href="${origin+alternate(true)}">
<link rel="alternate" hreflang="en" href="${origin+alternate(false)}">
<link rel="icon" href="${url('brand.svg')}" type="image/svg+xml">
<link rel="preload" href="${url('assets/geist.woff2')}" as="font" type="font/woff2" crossorigin>
<link rel="stylesheet" href="${url('style.css')}"><script defer src="${url('app.js')}"></script></head>
<body><a class="skip" href="#main">${T('Skip to content','跳至正文')}</a>${header}<main id="main">${inner}</main>${footer}${help}</body></html>`)
}
draw("",false)
draw("",true)
for(const p of pages)draw(p.id,p.zh,p)
for(const section of sections)for(const zh of [false,true])draw("",zh,undefined,section)
for(const [url,html] of output) {
  const dir="dist/"+url
  for(const [,href] of html.matchAll(/href="([^"]+)"/g)){
    if(/^https?:/.test(href)||/\.(css|svg|woff2)$/.test(href))continue
    const [file,fragment,extra]=href.split("#")
    const target=file?path.posix.join("/",url,file).slice(1):url
    if(!output.has(target))throw Error("missing "+url+" -> "+href+" ("+target+")")
    if(fragment!==undefined){
      const anchor=decodeURIComponent(fragment)
      if(!anchor||extra!==undefined||!output.get(target).includes(' id="'+escape(anchor)+'"'))
        throw Error("missing fragment "+url+" -> "+href)
    }
  }
  fs.mkdirSync(dir,{recursive:true})
  fs.writeFileSync(dir+"index.html",html+"\n")
}
fs.writeFileSync("dist/sitemap.xml",'<?xml version="1.0" encoding="UTF-8"?>\n<urlset xmlns="http://www.sitemaps.org/schemas/sitemap/0.9">\n'+[...output.keys()].map(x=>"<url><loc>"+origin+x+"</loc></url>").join("\n")+"\n</urlset>\n")
console.log(name,output.size,"pages written and checked")
