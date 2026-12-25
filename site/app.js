"use strict"

const all=(selector,root=document)=>[...root.querySelectorAll(selector)]
const first=selector=>document.querySelector(selector)
const zh = document.documentElement.lang==="zh-CN"
const base=document.documentElement.dataset.base
const menu=first(".menu"),nav=first("#navigation")
function showMenu(value){
  menu.setAttribute("aria-expanded",String(value))
  nav.classList.toggle("open",value)
}
menu.addEventListener("click",()=>showMenu(menu.getAttribute("aria-expanded")!=="true"))
document.addEventListener("click",e=>{if(!e.target.closest("header"))showMenu(false)})
const toast=first("#toast")
let pendingToast
function announce(s){
  toast.textContent=s
  toast.classList.add("shown")
  clearTimeout(pendingToast)
  pendingToast=setTimeout(()=>toast.classList.remove("shown"),1700)
}
for(const btn of all(".copy")){
  btn.addEventListener("click",async()=>{
    const source=btn.closest(".code").querySelector("code")
    try{
      await navigator.clipboard.writeText(source.textContent)
      btn.classList.add("copied")
      announce(zh?"已复制":"Copied")
      setTimeout(()=>btn.classList.remove("copied"),1700)
    }catch{
      const range=document.createRange()
      range.selectNodeContents(source)
      const sel=getSelection()
      sel.removeAllRanges()
      sel.addRange(range)
      announce(zh?"已选中，请手动复制":"Selected. Use your copy shortcut.")
    }
  })
}
const tabs=all('[role="tab"]')
function choose(target){
  tabs.forEach((btn,i)=>{
    const active=i===target
    btn.tabIndex=active?0:-1
    btn.setAttribute("aria-selected",String(active))
    document.getElementById(btn.getAttribute("aria-controls")).hidden=!active
  })
}
tabs.forEach((btn,i)=>{
  btn.addEventListener("click",()=>choose(i))
  btn.addEventListener("keydown",ev=>{
    const index={ArrowLeft:(i+tabs.length-1)%tabs.length,ArrowRight:(i+1)%tabs.length,Home:0,End:tabs.length-1}[ev.key]
    if(typeof index!=="number")return
    ev.preventDefault()
    choose(index)
    tabs[index].focus()
  })
})
const dialog=first("dialog")
const input=dialog.querySelector("input")
const results=first(".matches")
let pages
function message(s){
  const text=document.createElement("p")
  text.textContent=s
  results.replaceChildren(text)
}
function search(){
  if(!pages)return
  const terms=input.value.toLowerCase().split(/\s+/).filter(Boolean)
  const hits=pages.map(p=>{
    const fields=[p.title,p.sectionTitle||"",p.group,p.desc,p.text].map(s=>s.toLowerCase())
    const matches=terms.map(q=>fields.findIndex(t=>t.includes(q)))
    return {p,rank:matches.includes(-1)?-1:matches.reduce((sum,i)=>sum+5-i,0)}
  }).filter(x=>x.rank>=0).sort((a,b)=>b.rank-a.rank)
  if(!hits.length)return message(zh?"没有匹配的章节":"No matching chapters")
  results.replaceChildren()
  for(const {p} of hits.slice(0,24)){
    const link=document.createElement("a")
    link.href=base+p.path
    const group=document.createElement("small"),title=document.createElement("b"),desc=document.createElement("span")
    group.textContent=[p.sectionTitle,p.group].filter(Boolean).join(" / ")
    title.textContent=p.title
    desc.textContent=p.desc
    link.append(group,title,desc)
    results.append(link)
  }
}
async function openSearch(){
  showMenu(false)
  if(!dialog.open)dialog.showModal()
  input.value=""
  input.focus()
  if(!pages){
    message(zh?"正在读取文档…":"Loading chapters…")
    try{
      const response=await fetch(base+"search.json")
      if(!response.ok)throw Error("Unavailable")
      pages=(await response.json()).filter(p=>p.zh===zh)
    }catch{return message(zh?"无法加载搜索索引。请使用文档目录。":"Search is unavailable. Browse the table of contents.")}
  }
  search()
}
first("[data-open-search]").addEventListener("click",openSearch)
input.addEventListener("input",search)
dialog.addEventListener("click",e=>{if(e.target===dialog)dialog.close()})
dialog.addEventListener("keydown",ev=>{
  const a=all("a",results)
  if(!a.length)return
  if(ev.key==="Enter"&&ev.target===input){ev.preventDefault();a[0].click();return}
  if(ev.key!=="ArrowUp"&&ev.key!=="ArrowDown")return
  ev.preventDefault()
  const idx=a.indexOf(document.activeElement)+(ev.key==="ArrowDown"?1:-1)
  if(idx<0||idx>=a.length)input.focus()
  else a[idx].focus()
})
document.addEventListener("keydown",ev=>{
  if(dialog.open)return
  if(ev.key==="Escape"&&nav.classList.contains("open")){showMenu(false);menu.focus()}
  if((ev.key==="/"&&!ev.altKey&&!ev.ctrlKey&&!ev.metaKey)||(ev.key.toLowerCase()==="k"&&(ev.ctrlKey||ev.metaKey))){
    ev.preventDefault()
    openSearch()
  }
})
const anchors=all(".contents a")
if(anchors.length){
  const sections=anchors.map(a=>document.getElementById(decodeURIComponent(a.hash.slice(1))))
  function highlight(){
    let selected=0
    sections.forEach((s,i)=>{if(s&&s.getBoundingClientRect().top<155)selected=i})
    anchors.forEach((link,i)=>link.classList.toggle("current",selected===i))
  }
  window.addEventListener("scroll",highlight,{passive:true})
  highlight()
}
