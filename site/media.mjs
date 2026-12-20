// The lettering uses one 16-unit grid for the two wordmarks.
const glyphs = {
  C: "M5 1H15V5H6.5L4.5 8L6.5 11H15V15H5L0 8Z",
  X: "M0 1H5L8 5L11 1H16L10.8 8L16 15H11L8 11L5 15H0L5.2 8Z",
}
export function letters(name, ink="currentColor") {
  return [...name].map((c,i)=>`<path transform="translate(${i*16})" d="${glyphs[c]}" fill="${ink}"/>`).join('')
}
export function logo(name) {
  return `<svg viewBox="0 0 ${name.length*16} 16" role="img" aria-label="${name}">${letters(name)}</svg>`
}
const paths = {
  arrow:"M4 12h16m-7-7 7 7-7 7",
  external:"M6 18 18 6M7 6h11v11",
  menu:"M3 7h18M3 17h18", close:"m5 5 14 14M5 19 19 5",
  copy:"M9 9h11v12H9zM15 6V3H4v12h2",
  check:"m4 13 5 5L20 6", search:"M16 16l5 5M18 10.5a7.5 7.5 0 1 1-15 0a7.5 7.5 0 1 1 15 0",
  globe:"M22 12A10 10 0 1 1 2 12a10 10 0 1 1 20 0M2 12h20M12 2c-5 5-5 15 0 20 5-5 5-15 0-20Z",
  plus:"M5 12h14 M12 5v14", code:"m8 6-6 6 6 6M16 6l6 6-6 6M14 3l-4 18",
  left:"M20 12H4m7-7-7 7 7 7", terminal:"m3 6 6 6-6 6m9 0h9",
  book:"M12 6C9 3 6 3 2 4v15c4-1 7-1 10 1 3-2 6-2 10-1V4c-4-1-7-1-10 2v14",
}
export function icon(name) {
  if(name==="github")return `<svg viewBox="0 0 24 24" aria-hidden="true"><path fill="currentColor" d="M12 1a11 11 0 0 0-3.48 21.43c.55.1.75-.24.75-.53v-2.09c-3.07.67-3.71-1.29-3.71-1.29-.5-1.28-1.22-1.61-1.22-1.61-1-.69.07-.67.07-.67 1.1.08 1.68 1.14 1.68 1.14.98 1.68 2.57 1.2 3.2.92.1-.71.39-1.2.7-1.47-2.45-.28-5.03-1.23-5.03-5.45 0-1.2.43-2.18 1.14-2.96-.11-.28-.49-1.4.11-2.92 0 0 .92-.3 3.02 1.13a10.37 10.37 0 0 1 5.51 0c2.1-1.43 3.02-1.13 3.02-1.13.6 1.52.23 2.64.11 2.92.71.78 1.14 1.76 1.14 2.96 0 4.23-2.58 5.16-5.04 5.44.4.34.75 1.01.75 2.04v3.04c0 .29.2.64.76.53A11 11 0 0 0 12 1Z"/></svg>`
  return `<svg aria-hidden="true" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round"><path d="${paths[name]}"/></svg>`
}
