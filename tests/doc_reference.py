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
parser.add_argument("--book", type=Path, help="verify a local copy of the pinned v20250209 archive offline")
parser.add_argument("--clean-path", action="store_true", help="also clear PATH for Windows queries")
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
        if (os.name != "nt" or options.clean_path) and not generate:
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
        check(result["compilerUsed"] is False, "lookup attempted compiler analysis")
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
    (root / ".git").mkdir(parents=True)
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



def sha(file):
    return hashlib.sha256(file.read_bytes()).hexdigest()


def overloads(root):
    (root / ".git").mkdir(parents=True)
    source = save(root / "include/member.hpp", """#pragma once
namespace graph {
/// Select the first lane.
int score(int lane = 1);
struct Reader {
    int get() &;
    int get() const &;
    int get() &&;
};
}
""")
    save(root / "src/member.cpp", '#include "../include/member.hpp"\n'
         'namespace graph { int score(int value) { return value; } }\n')
    save(root / "include/tag.hpp", "namespace graph { int tag(double x); }\n")
    save(root / "tag.hpp", "namespace graph { int tag(int x); }\n")
    score = lookup(root, "graph::score")
    check(score["total"] == 2 and not score["overloads"], score)
    record = score["matches"][0]
    check(record["evidence"] == "source-text" and record["extraction"] == "lexical", record)
    declaration, comment = record["sources"]
    check(declaration["sha256"] == comment["sha256"] == sha(source) and
          declaration["jump"]["uri"] == comment["jump"]["uri"] == source.as_uri(), record)
    check(declaration["jump"]["line"] == 4 and declaration["jump"]["column"] == 5 and
          comment["jump"]["line"] == 3 and comment["jump"]["endLine"] == 3, record)
    results = lookup(root, "graph::tag")
    check([item["file"] for item in results["matches"]] == ["include/tag.hpp", "tag.hpp"] and
          results["overloads"] and not results["ambiguous"], results)
    limited = lookup(root, "graph::Reader::get()", "--limit", "1")
    check(limited["total"] == 3 and limited["overloads"] and limited["truncated"], limited)
    for suffix, line in [("&", 6), (" const &", 7), ("&&", 8)]:
        obj = lookup(root, "graph::Reader::get()" + suffix)
        check(obj["total"] == 1 and not obj["overloads"] and obj["matches"][0]["line"] == line, obj)
    lookup(root, "graph::Reader::get() const &&", code=1)
    invalid = lookup(root, "graph::Reader::get() other", code=1)
    check(invalid["error"]["code"] == "arguments", invalid)
    report["signatures"] = {"cvref": 3, "sameLocationInDifferentFiles": True,
                            "redeclared": score["total"]}


def snapshots(root):
    save(root / "cx.toml", '[package]\nname="draw"\n')
    unit = save(root / "src/draw.cppm", MODULE)
    api_dir = root / ".cx/doc"
    html = save(api_dir / "index.html", '<article id="area-1"></article>\n')
    anchor = "area-1"
    symbol = {"kind": "Function", "qualified": "geometry::area", "signature": "int area(int length)",
              "package": "draw", "label": "draw:src/draw.cppm", "sourcePath": "src/draw.cppm",
              "line": 5, "column": 5, "usr": "USR-area", "module": "pkg_widgets",
              "anchor": anchor, "comment": "Square from the API.", "sourceSha256": sha(unit)}
    index = save(api_dir / "api.json", json.dumps({
        "schema": 1, "analysis": "clang-ast", "symbols": [symbol]}))
    query = "geometry::area(int)"
    hit = lookup(root, query, "--offline")["matches"][0]
    record = hit["sources"][0]
    check(hit["file"] == "src/draw.cppm" and hit["sourceStatus"] == "matching" and
          hit["evidence"] == "api-snapshot" and record["reportedAnalysis"] == "clang-ast" and
          record["sha256"] == sha(index) and record["sourceSha256"] == sha(unit), hit)
    check(record["htmlUri"] == html.as_uri() + "#" + anchor and record["indexUri"] == index.as_uri() and
          record["jump"]["uri"] == unit.as_uri() and record["jump"]["line"] == 5, hit)
    check(len(hit["sources"]) == 3 and hit["sources"][1]["evidence"] == "source-text", hit)
    before = unit.stat()
    original = unit.read_bytes()
    unit.write_bytes(original.replace(b"square", b"newest"))
    os.utime(unit, ns=(before.st_atime_ns, before.st_mtime_ns))
    check(unit.stat().st_size == before.st_size and unit.stat().st_mtime_ns == before.st_mtime_ns,
          "could not reproduce a same-size edit at the original timestamp")
    current = lookup(root, query, "--offline")
    check(current["total"] == 1 and current["matches"][0]["source"] == "declaration" and
          "newest" in current["matches"][0]["documentation"] and
          current["diagnostics"][0]["code"] == "reference-stale", current)
    old = lookup(root, query, "--offline", "--source", "api")["matches"][0]
    old_origin = old["sources"][0]
    check(old["historical"] and old["sourceStatus"] == "modified" and "jump" not in old_origin and
          old_origin["currentSha256"] == sha(unit) != old_origin["sourceSha256"], old)
    explicit = lookup(root, query, "--offline", "--api", index)
    check([row["source"] for row in explicit["matches"]] == ["declaration", "api"], explicit)
    check("modified" in lookup(root, query, "--source", "api", machine=False), "missing stale label")
    unit.write_bytes(original.replace(b"area", b"size"))
    absent = lookup(root, query, "--offline", code=1)
    check(absent["status"] == "not-found" and absent["diagnostics"][0]["code"] == "reference-stale",
          absent)
    unit.unlink()
    lookup(root, query, "--offline", code=1)
    missing = lookup(root, query, "--source", "api")["matches"][0]
    check(missing["sourceStatus"] == "missing" and missing["historical"] and
          "jump" not in missing["sources"][0], missing)
    unit.write_bytes(original)
    restored = lookup(root, query, "--offline")["matches"][0]
    check(restored["sourceStatus"] == "matching" and restored["sources"][0] == record, restored)
    report["snapshots"] = {"sourceSha256": sha(unit), "sameSizeAndTimestamp": True,
                           "states": ["matching", "modified", "missing", "matching"]}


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
    citation = first["sources"][0]
    if options.generate:
        check(citation["sourceStatus"] == "matching" and citation["sourceSha256"] == sha(module) and
              citation["reportedAnalysis"] == "clang-ast" and citation["jump"]["uri"] == module.as_uri(),
              citation)
    else:
        check(citation["sourceStatus"] == "unverified" and "jump" not in citation and
              first["documentationSource"] == "source-text" and
              "square of the length" in first["documentation"], first)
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



def pinned_book(root):
    (root / ".git").mkdir(parents=True)
    archive = options.book.resolve(strict=True)
    digest = "ac50671a1f52d7f0ab0911d14450eb35e8c2f812edd0e426b2cd1e3d9db91d6f"
    check(sha(archive) == digest, "expected cppreference-doc v20250209 html-book.tar.xz")
    cache = root / ".cx/reference/html-book-20250209.tar.xz"
    cache.parent.mkdir(parents=True, exist_ok=True)
    cache.write_bytes(archive.read_bytes())
    sample = lookup(root, "std::bitset", "--offline", "--refresh")
    hit = sample["matches"][0]
    source = hit["sources"][0]
    book = source["book"]
    check(book == sample["scan"]["cppreference"] and book["sha256"] == digest and
          book["kind"] == "cache" and book["origin"] == "verified-cache" and
          book["edition"] == "20250209" and book["uri"] == cache.as_uri(), sample)
    check(hit["index"] == "doxygen" and hit["evidence"] == "reference-page" and hit["excerpt"] and
          source["jump"] == {"kind": "archive-member", "uri": cache.as_uri(),
                             "member": "reference/en/cpp/utility/bitset.html"}, hit)
    saved = cache.stat()
    old = cache.read_bytes()
    cache.write_bytes(old[:-1] + bytes([old[-1] ^ 1]))
    os.utime(cache, ns=(saved.st_atime_ns, saved.st_mtime_ns))
    bad = lookup(root, "std::bitset", "--offline", code=1)
    check(bad["error"]["code"] == "integrity", bad)
    supplied = lookup(root, "std::bitset", "--offline", "--cppreference", archive)
    direct = supplied["matches"][0]["sources"][0]
    check(direct["sha256"] == source["sha256"] and direct["book"]["kind"] == "archive" and
          direct["book"]["origin"] == "supplied" and direct["jump"]["uri"] == archive.as_uri(), direct)
    cache.write_bytes(old)
    restored = lookup(root, "std::bitset", "--offline")["matches"][0]["sources"][0]
    check(restored == source, restored)
    report["offlineBook"] = {"edition": book["edition"], "archiveSha256": digest,
                             "pageSha256": source["sha256"], "tagSha256": book["tagSha256"],
                             "member": source["page"], "damagedCacheRejected": True,
                             "explicitArchiveOverridesCache": True, "restored": True}


def standard(root):
    root.mkdir()
    (root / ".git").mkdir()
    for name, suffix in [("std::vector<int>", "container/vector"),
                         ("std::vector<int>::push_back", "container/vector/push_back"),
                         ("std::ranges::sort", "algorithm/ranges/sort"),
                         ("std::format", "utility/format/format"),
                         ("<vector>", "header/vector"), ("std::expected", "utility/expected"),
                         ("std::filesystem::path", "filesystem/path"), ("constexpr", "language/constexpr")]:
        data = lookup(root, name, "--offline")
        check(data["matches"][0]["url"] == "https://en.cppreference.com/w/cpp/" + suffix + ".html", data)
    related = lookup(root, "std::vector::push_back(int, int)", "--offline", code=1)
    page = related["related"][0]
    check(related["total"] == 0 and not related["ok"] and not related["matches"] and
          related["diagnostics"][0]["code"] == "reference-signature" and
          page["sources"][0]["jump"] == {"kind": "url", "uri": page["url"]}, related)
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
        citation = hit["sources"][0]
        check(hit["excerpt"] == "Read a bit & check the index." and citation["sha256"] == sha(page) and
              citation["book"]["uri"] == source.as_uri() and citation["book"]["origin"] == "supplied", hit)
        if source == archive:
            check(citation["jump"] == {"kind": "archive-member", "uri": archive.as_uri(),
                                       "member": page.relative_to(directory).as_posix()}, citation)
        else:
            check(citation["jump"] == {"kind": "file", "uri": page.as_uri()}, citation)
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
    # An ancestor checkout (including a user's HOME repository) must not
    # accidentally become the lookup scope of an isolated plain-source fixture.
    (base / ".git").mkdir()
    local(base / "普通目录")
    overloads(base / "Member #1 % 位置")
    snapshots(base / "Index #1 % 项目")
    api(base / "CX project")
    if options.book:
        pinned_book(base / "pinned")
    standard(base / "references")

report["passed"] = True
body = json.dumps(report, indent=2) + "\n"
if options.out:
    options.out.write_text(body)
print(body, end="")
