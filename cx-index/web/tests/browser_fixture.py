#!/usr/bin/env python3
"""Optional actual loopback-only UI fixture browser acceptance; no live index."""
from functools import partial
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
import threading
from playwright.sync_api import sync_playwright, expect

ROOT=Path(__file__).resolve().parent.parent
class Handler(SimpleHTTPRequestHandler):
    def log_message(self, *args):
        pass

with ThreadingHTTPServer(("127.0.0.1",0),partial(Handler,directory=str(ROOT))) as server:
    thread=threading.Thread(target=server.serve_forever,daemon=True)
    thread.start()
    origin="http://127.0.0.1:"+str(server.server_port)
    with sync_playwright() as playwright:
        browser=playwright.chromium.launch(executable_path="/usr/bin/chromium",headless=True,chromium_sandbox=True)
        context=browser.new_context(viewport={"width":1440,"height":900})
        remote=[]
        def local_only(route):
            if route.request.url.startswith(origin+"/"):
                route.continue_()
            else:
                remote.append(route.request.url)
                route.abort()
        context.route("**/*",local_only)
        page=context.new_page()
        page.goto(origin+"/")
        expect(page.get_by_role("heading",name="Find C++ packages.")).to_be_visible()
        page.keyboard.press("/")
        expect(page.locator("#top-q")).to_be_focused()
        page.locator("#top-q").fill("fmt")
        page.locator("#top-q").press("Enter")
        expect(page.locator("#result-count")).to_have_text("2 fixture results")
        expect(page.locator("#result-list [data-package-id]")).to_have_count(2)
        expect(page.get_by_text("Partial fixture coverage")).to_be_visible()
        expect(page.locator("#result-heading")).to_be_focused()
        page.locator("#provider").select_option("vcpkg")
        expect(page.locator("#result-count")).to_have_text("1 fixture result")
        expect(page.locator("#result-list .coord")).to_have_text("vcpkg/default/fmt@11.2.0#1")
        page.go_back()
        expect(page.locator("#result-count")).to_have_text("2 fixture results")
        page.locator("#top-q").fill("absent-package")
        page.locator("#top-q").press("Enter")
        expect(page.locator("#empty-state")).to_be_visible()
        expect(page.locator("#error-state")).to_be_hidden()
        page.goto(origin+"/?view=results&snapshot=unavailable")
        expect(page.locator("#error-state")).to_be_visible()
        expect(page.locator("#empty-state")).to_be_hidden()
        page.locator("#reset-error").click()
        expect(page.locator("#result-count")).to_have_text("5 fixture results")
        assert "snapshot=fixture-local-01" in page.url
        page.set_viewport_size({"width":320,"height":700})
        assert page.evaluate("document.documentElement.scrollWidth <= window.innerWidth")
        expect(page.locator("#provider")).to_be_visible()
        page.locator("#provider").select_option("conan")
        expect(page.locator("#result-count")).to_have_text("1 fixture result")
        assert not remote, remote
        browser.close()
        print("Observed desktop_keyboard_search=1 same_name_results=2 facet_history=1 empty_error_separate=1 recovery=1 mobile320=1 outbound_requests=0")
    server.shutdown()
