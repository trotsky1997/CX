import test from "node:test";
import assert from "node:assert/strict";
import fs from "node:fs/promises";
const url=name=>new URL("../"+name,import.meta.url);
test("fixture HTML offers search labels, no-JS preview and distinct state containers",async()=>{
 const html=await fs.readFile(url("index.html"),"utf8");
 for(const text of ['name="robots" content="noindex,nofollow"','Local UI fixture','name="q"','for="top-q"','for="hero-q"','aria-live="polite"','id="empty-state"','id="error-state"','role="alert"','<noscript>','href="#main"','aria-label="Main navigation"'])assert.ok(html.includes(text),text);
 assert.doesNotMatch(html,/<script[^>]*src="https?:/);
 const css=await fs.readFile(url("style.css"),"utf8");assert.match(css,/@media\(max-width:450px\)/);assert.match(css,/:focus-visible/);assert.match(css,/prefers-reduced-motion/);
});
