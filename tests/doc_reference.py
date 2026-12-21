#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exercise CX symbol references with no compiler, project SDK or network by default."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import tempfile
import zipfile

parser = argparse.ArgumentParser()
parser.add_argument("--cx", required=True, type=Path)
parser.add_argument("--tmp", required=True, type=Path)
parser.add_argument("--out", type=Path)
parser.add_argument("--generate", action="store_true", help="also run cx doc with Clang")
parser.add_argument("--live", action="store_true", help="refresh the pinned public HTML book")
options = parser.parse_args()
cx = options.cx.resolve(strict=True)
options.tmp.mkdir(exist_ok=True, parents=True)
report = {"format": "cx-doc-reference-test/1", "checks": 0, "passed": False,
          "binarySha256": hashlib.sha256(cx.read_bytes()).hexdigest()}


def check(ok, message):
    if not ok:
        raise RuntimeError(str(message))
    report["checks"] += 1


def save(file, body):
    file.parent.mkdir(parents=True, exist_ok=True)
    file.write_text(body, encoding="utf-8")
    return file


def run(root, *argv, code=0, network=False, machine=True, generate=False):
    cmd = [str(cx), *map(str, argv)]
    if machine:
        cmd += ["--json"]
    env = dict(os.environ, NO_COLOR="1", CX_CPPREFERENCE="")
    missing = str(root / "no-such-tool")
    if not generate:
        env.update(CX_CXX=missing, CX_CXC=missing, CX_SCANNER=missing)
    if not network:
        env.update(CX_CURL=missing, ALL_PROXY="http://127.0.0.1:1", NO_PROXY="")
        if os.name != "nt" and not generate:
            env["PATH"] = ""
    p = subprocess.run(cmd, cwd=root, text=True, encoding="utf-8", capture_output=True,
                       timeout=180, env=env)
    check(p.returncode == code, f"{cmd} returned {p.returncode}\n{p.stdout[-1600:]}\n{p.stderr[-900:]}")
    if not machine:
        return p.stdout
    result = json.loads(p.stdout)
    if not generate and argv[0:2] == ("doc", "reference") and code == 0:
        check(result["format"] == "cx-doc-reference/1" and result["schema"] == 1,
              "reference protocol")
        if not network:
            check(not result["networkUsed"], "query should have stayed local")
    return result


def lookup(root, symbol, *argv, **kwargs):
    return run(root, "doc", "reference", symbol, *argv, **kwargs)


SOURCE = r'''#pragma once
namespace geom::detail {
/// Compute the signed area.
/// @param x Width in metres.
int area(int x, int y = 1);
/** Floating-point area.
 * @returns Number of square metres.
 */
double area(double x, double y);
struct Shape {
 public:
    /// Read the radius.
    [[nodiscard]] int radius() const;
    int weight; ///< Measured in grams.
    /// Index a coordinate.
    int operator[](int index) const;
};
enum class Color { red, blue };
using Coordinate = int;
template<class T>
concept Sized = requires(T x) { x.size(); };
/// Keep the value.
template<class T> T identity(T value) { return value; }
} // namespace geom::detail
namespace other {
int area(int x);
}
#define AREA_LIMIT 100
#if 0
int Hidden();
#endif
const char* body = R"raw(
int NotCode();
)raw";
void run() { int OnlyLocal(); }
'''
MODULE = r'''export module pkg_widgets;
export namespace geometry {
/// Return the square of the length.
/// @param length Side length in metres.
int area(int length) { return length * length; }
/// Return the rectangle area.
double area(double a, double b) { return a * b; }
}
'''


def local(root):
    source = save(root / "include/shape.hpp", SOURCE)
    save(root / "docs/guide.md",
         "# Geometry\n\n## ~geom::detail::area~\n\nUses square metres.\n"
         "~~~cpp\nint NotMarkdown();\n~~~\n".replace("~", chr(96)))
    save(root / "build/log.hpp", "int NotCode();\n")
    save(root / ".cx/store/a/private.hpp", "int NotCode();\n")
    index = lookup(root, "area", "--offline")
    check(index["ambiguous"] and index["status"] == "ambiguous" and index["overloads"] and
          index["candidates"] == ["geom::detail::area", "other::area"], index)
    exact = lookup(root, "::geom::detail::area", "--offline")
    check(not exact["ambiguous"] and exact["overloads"] and exact["total"] == 3, exact)
    spans = exact["matches"][0]
    check(spans["line"] == 5 and spans["file"] == "include/shape.hpp" and
          "@param x" in spans["documentation"] and spans["sources"][1]["line"] == 3, spans)
    check(exact["matches"][2]["source"] == "markdown" and exact["matches"][2]["line"] == 3 and
          "square metres" in exact["matches"][2]["documentation"], exact)
    opt = lookup(root, "geom::detail::area(int, int)", "--path", source)
    check(opt["total"] == 1 and opt["matches"][0]["line"] == 5, opt)
    comment = lookup(root, "area(double,double)", source, "--source", "comment")
    check(comment["total"] == 1 and comment["matches"][0]["line"] == 6 and
          comment["matches"][0]["declarationLine"] == 9, comment)
    for symbol, kind in [("geom::detail::Shape::radius", "CXXMethod"),
                         ("geom::detail::Shape::weight", "Field"),
                         ("geom::detail::Shape::operator[]", "Operator"),
                         ("geom::detail::Color::red", "EnumConstant"),
                         ("geom::detail::Coordinate", "TypeAlias"),
                         ("geom::detail::Sized", "Concept"),
                         ("geom::detail::identity", "FunctionTemplate"),
                         ("AREA_LIMIT", "Macro")]:
        record = lookup(root, symbol, "--file", source)["matches"][0]
        check(record["kind"] == kind and record["qualified"] == symbol, record)
    detail = lookup(root, "weight", source)["matches"][0]
    check(detail["documentation"] == "Measured in grams.", detail)
    limited = lookup(root, "area", "--limit", "1")
    check(limited["truncated"] and len(limited["matches"]) == 1 and limited["ambiguous"], limited)
    for symbol in ("NotCode", "OnlyLocal", "NotMarkdown", "Hidden", "Missing", "ns::area"):
        missing = lookup(root, symbol, "--refresh", code=1)
        check(missing["status"] == "not-found" and not missing["networkUsed"], missing)
    human = lookup(root, "area(int,int)", "--file", source, machine=False)
    check("geom::detail::area" in human and "shape.hpp:5" in human and "@param x" in human,
          "human-readable result missing signature, comment or source")
    check(not (root / "cx.lock").exists() and not (root / ".cx/reference").exists(),
          "read-only local lookup mutated the directory")
    report["source"] = {"overloads": True, "ambiguous": True, "compiler": False}


def api(root):
    save(root / "cx.toml", '[package]\nname="widgets"\nexports=["pkg_widgets"]\n')
    module = save(root / "src/lib.cppm", MODULE)
    index = root / ".cx/doc/api.json"
    if options.generate:
        run(root, "doc", "--offline", "-j", "1", generate=True)
    else:
        save(index, json.dumps({"schema": 1, "symbols": [
            {"kind": "Function", "qualified": "geometry::area", "signature": "int area(int length)",
             "package": "widgets", "label": "src/lib.cppm", "line": 5, "column": 5, "usr": "a",
             "anchor": "a1", "module": "pkg_widgets", "comment": "Generated area documentation."},
            {"kind": "Function", "qualified": "geometry::area", "signature": "double area(double a, double b)",
             "package": "widgets", "label": "src/lib.cppm", "line": 7, "column": 8, "usr": "b",
             "anchor": "a2", "module": "pkg_widgets", "comment": "Rectangle."}]}))
    before = index.read_bytes()
    surface = lookup(root / "src", "geometry::area", "--offline")
    check(len(surface["matches"]) == 2 and surface["overloads"], surface)
    first = surface["matches"][0]
    check([s["kind"] for s in first["sources"]] == ["api", "declaration", "comment"] and
          first["module"] == "pkg_widgets" and first["line"] == 5, first)
    selected = lookup(root, "geometry::area(double,double)", "--api", index.parent,
                      "--source", "api", "-p", "widgets")
    check(selected["total"] == 1 and selected["matches"][0]["usr"], selected)
    before_lock = (root / "cx.lock").read_bytes() if (root / "cx.lock").exists() else None
    save(module, MODULE.replace("square of the length", "latest local result"))
    current = lookup(root, "geometry::area(int)", "--refresh")
    check(current["matches"][0]["source"] == "declaration" and
          "latest local result" in current["matches"][0]["documentation"], current)
    check(index.read_bytes() == before and
          (not before_lock or before_lock == (root / "cx.lock").read_bytes()), "lookup rewrote project state")
    invalid = save(root / "invalid.json", '{"symbols":{}}')
    check(lookup(root, "f", "--api", invalid, code=1)["error"]["code"] == "reference-api", "API accepted")
    report["api"] = {"generated": options.generate, "mergedSources": len(first["sources"])}


def standard(root):
    root.mkdir()
    for name, suffix in [("std::vector<int>", "container/vector"),
                         ("std::vector<int>::push_back", "container/vector/push_back"),
                         ("std::ranges::sort", "algorithm/ranges/sort"),
                         ("std::format", "utility/format/format"),
                         ("<vector>", "header/vector"), ("std::expected", "utility/expected"),
                         ("std::filesystem::path", "filesystem/path"), ("constexpr", "language/constexpr")]:
        data = lookup(root, name, "--offline")
        check(data["matches"][0]["url"] == "https://en.cppreference.com/w/cpp/" + suffix + ".html", data)
    check(not (root / ".cx").exists(), "built-in queries should not need a writable project")
    directory = root / "local book"
    tags = save(directory / "cppreference-doxygen-web.tag.xml",
                '<tagfile><compound kind="class"><name>std::bitset</name>'
                '<filename>cpp/utility/bitset</filename>'
                '<member kind="function"><name>test</name>'
                '<anchorfile>cpp/utility/bitset/test</anchorfile></member>'
                '<member kind="function"><name>escape</name>'
                '<anchorfile>cpp/../../outside</anchorfile></member>'
                '</compound></tagfile>')
    page = save(directory / "reference/en/cpp/utility/bitset/test.html",
                '<h1>std::bitset::test</h1><p>Read a <b>bit</b> &amp; check the index.'
                '<script>throw new Error("never show this")</script></p>')
    archive = root / "book.zip"
    with zipfile.ZipFile(archive, "w", compression=zipfile.ZIP_DEFLATED) as z:
        z.write(tags, tags.name)
        z.write(page, page.relative_to(directory).as_posix())
        z.writestr("../outside", "nothing should be extracted")
    for source in (directory, archive, tags):
        result = lookup(root, "std::bitset::test", "--cppreference", source, "--offline")
        hit = result["matches"][0]
        check(hit["index"] == "doxygen" and hit["url"].endswith("/cpp/utility/bitset/test.html"), hit)
        if source != tags:
            check(hit["excerpt"] == "Read a bit & check the index." and
                  hit["sources"][0]["sha256"] == hashlib.sha256(page.read_bytes()).hexdigest(), hit)
        lookup(root, "std::bitset::escape", "--cppreference", source, "--offline", code=1)
    check(not (root.parent / "outside").exists(), "archive traversal")
    save(tags, '<!DOCTYPE x [<!ENTITY a SYSTEM "file:///missing">]><tagfile/>')
    bad = lookup(root, "std::vector", "--cppreference", tags, "--offline", code=1)
    check(bad["error"]["code"] == "reference-book", bad)
    report["book"] = {"directory": True, "xml": True, "zip": True}
    if options.live:
        refreshed = lookup(root, "std::vector", "--refresh", network=True)
        check(refreshed["networkUsed"] and refreshed["matches"][0]["excerpt"], refreshed)
        saved = refreshed["scan"]["cppreference"]
        cached = root / saved["file"]
        check(cached.is_file() and saved["sha256"] == hashlib.sha256(cached.read_bytes()).hexdigest(),
              "unverified reference archive")
        extra = lookup(root, "std::bitset", "--offline")["matches"][0]
        check(extra["index"] == "doxygen" and extra["excerpt"] and extra["sources"][0]["page"],
              "expected a Doxygen-only match from the genuine HTML book")
        cached.write_bytes(b"bad")
        bad = lookup(root, "std::vector", "--offline", code=1)
        check(bad["error"]["code"] == "integrity", "damaged cache was accepted")
        report["public"] = {"edition": saved["edition"], "sha256": saved["sha256"],
                            "extra": extra["url"]}


with tempfile.TemporaryDirectory(dir=options.tmp, prefix="CX reference ") as tmp:
    base = Path(tmp)
    local(base / "普通目录")
    api(base / "CX project")
    standard(base / "references")

report["passed"] = True
body = json.dumps(report, indent=2) + "\n"
if options.out:
    options.out.write_text(body)
print(body, end="")
