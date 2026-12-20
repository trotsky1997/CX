import {letters} from "./media.mjs"

// Orthographic projection of a square board. Each tier has its own face,
// edge, pads and lettering so the drawing remains sharp at every scale.
const row=(count,fn)=>Array.from({length:count},(_,i)=>fn(i)).join("")
const plane="matrix(1 .5 -1 .5 0 0)"
const edge=(h,front,side)=>`
  <path d="M-225 -2l225 112v${h+2}l-218-109q-7-4-7-10Z" fill="${front}" stroke="#181913"/>
  <path d="M225 -2L0 110v${h+2}l218-109q7-4 7-10Z" fill="${side}" stroke="#181913"/>`
const square=(width,r,fill,color="#181913",line=1)=>`<rect x="${-width/2}" y="${-width/2}" width="${width}" height="${width}" rx="${r}" fill="${fill}" stroke="${color}" stroke-width="${line}"/>`
const cross=(x,y,c)=>`<path d="M${x-4} ${y}h8m-4-4v8" stroke="${c}" fill="none" stroke-width="1.1"/>`
const screw=(x,y,c)=>`<g transform="translate(${x} ${y})"><circle r="4.6" fill="none" stroke="${c}" stroke-width="1.2"/><path d="M-2.5 0h5" stroke="${c}"/></g>`
const copper=(x,y)=>`<circle cx="${x}" cy="${y}" r="2.5" fill="#f5ad47" stroke="#241e13"/>`
function rim(dark) {
  return row(4,k=>`<g transform="rotate(${90*k})">
    ${row(27,i=>`<rect x="${-91+i*6.8}" y="-112" width="4" height="10" rx=".7" fill="${dark?'#d9c7aa':'#565853'}" />`)}
    ${screw(-102,-102,dark?'#dddcd4':'#30322d')}</g>`)
}
function tier(name,kind,y,code) {
  const top=kind===0,middle=kind===1,dark=kind===2
  const ink=name==="CX"?"#151612":"#fff"
  const stroke=top?ink:dark?"#e5e4dc":"#191a15"
  const thick=top?23:middle?13:22
  const side=top?["var(--edge)","var(--edge2)"]:dark?["#1a1c19","#333531"]:["#b0b2ab","#898e89"]
  const surface=top?"url(#paint)":middle?"#ecece6":"#2b2e2b"
  const details=top?`${square(210,8,"none",ink,.9)}
     ${row(4,k=>`<g transform="rotate(${k*90})">${screw(-97,-97,ink)}</g>`)}
     <path d="M-87 -80h34M87 80H53" stroke="${ink}" stroke-width="2" />
     <g transform="translate(-85 -82)" fill="${ink}">${row(19,i=>`<rect x="${i*2.3}" width="${i%4?1:1.8}" height="8"/>`)}</g>
     <g transform="scale(${name.length===2?4.5:3.35}) translate(-${8*name.length} -8)">${letters(name,ink)}</g>
     <text x="-85" y="80" fill="${ink}" font-size="9">${name}  /  ${code}</text>`:
    `${rim(dark)}${square(160,8,"none",stroke,1)}${square(140,7,dark?"#20221f":"#d0d3cb",stroke,1.5)}
    ${row(4,k=>`<g transform="rotate(${90*k})">${row(9,i=>`<path d="M${i*13-59} -96v8l6 6v8" fill="none" stroke="${stroke}" opacity=".6"/>${copper(i*13-59,-96)}`)}</g>`)}
    ${row(10,i=>row(10,j=>copper(i*12-54,j*12-54)))}`
  return `<g class="tier t${kind}" transform="translate(302 ${y})"><g class="float-layer">
    ${edge(thick,side[0],side[1])}
    ${row(2,i=>`<g transform="scale(${i?1:-1} 1)">
       ${row(29,j=>`<path d="M${18+j*6.9} ${105-j*3.45}v${thick-3}" stroke="${top?"#451703":"#0e100e"}" opacity="${middle?.34:top?.18:.9}" stroke-width="${dark?2.7:1}"/>`)}
    </g>`)}
    <g transform="${plane}">${square(230,9,surface,"#191b16",1.6)}${details}</g>
    ${top?`<circle cx="0" cy="121" r="2.8" fill="#181913"/><path d="m-216 1 25 12" stroke="${stroke}" stroke-width="1.4"/>`:""}
  </g></g>`
}
export function chip(name,description) {
  const text=name==="CX"?"BUILD":"C++"
  return `<svg class="chip" viewBox="0 0 604 496" role="img" aria-label="${description}">
  <defs>
    <linearGradient id="paint" x1="0" x2=".95" y1="0" y2=".8"><stop stop-color="var(--bright)"/><stop offset=".74" stop-color="var(--accent)"/></linearGradient>
    <pattern id="dots" width="16" height="16" patternUnits="userSpaceOnUse"><circle r=".85" cx="8" cy="8" fill="#95988f" opacity=".45"/></pattern>
    <radialGradient id="fade"><stop offset=".68" stop-color="white"/><stop offset="1" stop-color="white" stop-opacity="0"/></radialGradient>
    <mask id="fog"><rect width="604" height="496" fill="url(#fade)"/></mask>
  </defs>
  <rect width="604" height="496" fill="url(#dots)" mask="url(#fog)"/>
  <g stroke="#888c82" fill="none" stroke-width=".9">
    <path d="M302 12V480M32 173 302 38l270 135M32 327l270 135 270-135m-495-177v189m450-189v189" stroke-dasharray="3 5" opacity=".8"/>
    <path d="M40 124l526 263m0-263L40 387" opacity=".35"/>
    ${cross(77,53,'#80837a')}${cross(527,53,'#80837a')}${cross(77,435,'#80837a')}${cross(527,435,'#80837a')}
  </g>
  <g transform="translate(302 354) ${plane}" opacity=".11">${square(235,10,"#161716","none")}</g>
  ${tier(name,2,327,text)}
  ${tier(name,1,241,text)}
  ${tier(name,0,153,text)}
  </svg>`
}
