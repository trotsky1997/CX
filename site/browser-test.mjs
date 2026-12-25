import assert from "node:assert/strict"
import fs from "node:fs/promises"
import http from "node:http"
import path from "node:path"
import { fileURLToPath } from "node:url"
import { createRequire } from "node:module"
import { execFileSync } from "node:child_process"

const require = createRequire(import.meta.url)
const { chromium } = require(process.env.PLAYWRIGHT_MODULE || "playwright")
const directory = path.dirname(fileURLToPath(import.meta.url))
const root = path.join(directory, "dist")
const project = JSON.parse(await fs.readFile(path.join(directory,"project.json"),"utf8"))
execFileSync(process.execPath, [path.join(directory,"build.mjs")], {stdio:"inherit"})

// Serve the same relative paths as a project Pages site, without publishing.
const prefix = "/" + project.name + "/"
const mime = {".html":"text/html; charset=utf-8",".js":"text/javascript",".css":"text/css",".json":"application/json",".svg":"image/svg+xml",".woff2":"font/woff2"}
const server = http.createServer(async (req,res) => {
  try {
    const pathname = decodeURIComponent(new URL(req.url,"http://localhost").pathname)
    if (!pathname.startsWith(prefix)) throw Error("outside site")
    const local = pathname.slice(prefix.length)
    const name = path.resolve(root,local.endsWith("/")||!local?local+"index.html":local)
    if (!name.startsWith(root+path.sep)) throw Error("outside site")
    const bytes = await fs.readFile(name)
    res.writeHead(200,{"Content-Type":mime[path.extname(name)]||"application/octet-stream"})
    res.end(bytes)
  } catch {
    res.writeHead(404)
    res.end()
  }
})
await new Promise((resolve,reject)=>server.once("error",reject).listen(0,"127.0.0.1",resolve))
const url = "http://127.0.0.1:" + server.address().port + prefix
let browser
try {
  browser=await chromium.launch({executablePath:process.env.CHROMIUM_PATH||undefined,headless:true})
  const desktop=await browser.newContext({viewport:{width:1280,height:900},permissions:["clipboard-read","clipboard-write"]})
  const page=await desktop.newPage()
  await page.goto(url)
  const section=page.locator("#navigation [data-section=guides]")
  await section.focus()
  await page.keyboard.press("Enter")
  await page.waitForURL(url+"guides/")
  assert.equal(await page.locator("#navigation [data-section=guides]").getAttribute("aria-current"),"page")
  // Section links can be used entirely by keyboard.
  const card=page.locator(".chapter-card").first()
  const expected=await card.evaluate(a=>a.href)
  await card.focus()
  await page.keyboard.press("Enter")
  await page.waitForURL(expected)
  assert.equal(await page.locator("#navigation [data-section=guides]").getAttribute("aria-current"),"location")

  await page.keyboard.press("/")
  await page.locator("dialog[open] input").waitFor()
  await page.locator("dialog input").fill("quickstart")
  const hit=page.locator(".matches a").first()
  await hit.waitFor()
  const searchTarget=await hit.evaluate(a=>a.href)
  await page.keyboard.press("ArrowDown")
  assert.equal(await hit.evaluate(a=>document.activeElement===a),true)
  await page.keyboard.press("Enter")
  await page.waitForURL(searchTarget)
  assert.equal(await page.locator("dialog[open]").count(),0)

  await page.goto(url+"guide/setup/")
  const copy=page.locator(".code .copy").first()
  const raw=await copy.evaluate(b=>b.closest(".code").querySelector("code").textContent)
  await copy.click()
  assert.equal(await page.evaluate(()=>navigator.clipboard.readText()),raw)
  await page.locator(".copy.copied").first().waitFor()
  assert.equal(await page.locator("#toast").innerText(),"Copied")
  await page.locator(".language").click()
  await page.waitForURL(url+"zh/guide/setup/")
  assert.equal(await page.locator("html").getAttribute("lang"),"zh-CN")
  await page.locator("#navigation [data-section=reference]").click()
  await page.waitForURL(url+"zh/reference/")
  await page.locator(".language").click()
  await page.waitForURL(url+"reference/")
  await page.goto(url)
  const tabs=page.getByRole("tab")
  await tabs.first().focus()
  await page.keyboard.press("ArrowRight")
  assert.equal(await tabs.nth(1).getAttribute("aria-selected"),"true")
  assert.equal(await tabs.first().getAttribute("aria-selected"),"false")
  assert.equal(await page.locator("#example-1").isVisible(),true)
  await desktop.close()

  const mobile=await browser.newContext({viewport:{width:390,height:844},isMobile:true,hasTouch:true})
  const narrow=await mobile.newPage()
  await narrow.goto(url)
  const menu=narrow.locator(".menu")
  const nav=narrow.locator("#navigation")
  assert.equal(await nav.isVisible(),false)
  await menu.click()
  assert.equal(await menu.getAttribute("aria-expanded"),"true")
  assert.equal(await nav.isVisible(),true)
  await nav.locator("[data-section=docs]").click()
  await narrow.waitForURL(url+"docs/")
  assert.equal(await nav.isVisible(),false)
  assert.equal(await narrow.locator(".chapter-grid").first().evaluate(el=>getComputedStyle(el).gridTemplateColumns.split(" ").length),1)
  await narrow.locator(".chapter-card").first().click()
  await narrow.locator(".chapters details summary").click()
  assert.equal(await narrow.locator(".chapters details").getAttribute("open"),"")
  assert.equal(await narrow.locator(".desktopchapters").isVisible(),false)
  await narrow.locator("[data-open-search]").click()
  await narrow.locator("dialog[open]").waitFor()
  await narrow.locator("dialog form button").click()
  assert.equal(await narrow.locator("dialog[open]").count(),0)
  await mobile.close()
  console.log(project.name,"Chromium desktop/mobile keyboard, search, clipboard, language and menu interactions passed")
} finally {
  await browser?.close()
  await new Promise(resolve=>server.close(resolve))
}
