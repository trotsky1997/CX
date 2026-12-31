# SPDX-License-Identifier: Apache-2.0
"""Source-bound edits and deterministic H3 growth fixtures. No compiler is invoked."""

from collections import defaultdict
import csv
import gzip
import json
import os
from pathlib import Path, PurePosixPath
import stat
import tempfile

if __package__:
    from .s40header_inputs import digest, fields, read, require
else:
    from s40header_inputs import digest, fields, read, require


# Anchors are byte substrings, not lines. Preserve CRLF, comments and unrelated text.
EDITS = (
    ("n2", "single-header", "dev/src/support/memory/arena.h",
     "residual == 0 ? 0 : alignment - residual", "(alignment - residual) & (alignment - 1)"),
    ("n2", "single-implementation", "dev/src/native/asm/module_symbols.cpp",
     "return c >= '0' && c <= '9';", "return static_cast<unsigned>(c - '0') < 10;"),
    ("x1", "single-header", "support/cx/json_hex.hpp",
     "return static_cast<char>(nibble<10?'0'+nibble:(upper?'A':'a')+nibble-10);",
     "if(nibble<10)return static_cast<char>('0'+nibble);\n"
     "    return static_cast<char>((upper?'A':'a')+nibble-10);"),
    ("x1", "module-header", "support/cx/core/result.hpp",
     'code(), op.empty() ? "" : " [", op, op.empty() ? "" : "]"',
     'code(), !op.empty() ? " [" : "", op, !op.empty() ? "]" : ""'),
    ("x1", "single-implementation", "src/cps_installed_component_query.cpp",
     'if (part == ".." || part == ".")', 'if (part == "." || part == "..")'),
)
SHADOW = {
    "n2": ("dev/src/lowir/support/memory/arena.h", "dev/src/support/memory/arena.h"),
    "x1": ("src/cx/json_profile.hpp", "support/cx/json_profile.hpp"),
}
SHAPES = ("fanout", "diamond", "repeat", "branch")
WIDTHS = (2, 4, 8, 16, 32)
UNITS = 8


def patch(path, source, old, new):
    if source is None:
        require(old is None, "insert must start absent")
        post = new.encode()
    else:
        require(source.count(old.encode()) == 1, "ambiguous edit anchor in " + path)
        post = source.replace(old.encode(), new.encode())
        require(post != source and post.count(new.encode()) == 1, "ambiguous restore in " + path)
    return {"path": path, "beforeSha256": None if source is None else digest(source),
            "afterSha256": digest(post), "old": old, "new": new}


def read_shadows(report, lookup):
    # The same absent path may occur in several cursors and multiple requests in one TU.
    pending, evidence = {}, defaultdict(list)
    with gzip.open(report / "candidates.csv.gz", "rt", newline="", encoding="utf-8") as stream:
        records = csv.reader(stream)
        cols = next(records)
        require(cols == "graph ordinal tu event request sequence path index group status pathCached".split(),
                "unexpected candidate table")
        for g, i, tu, event, req, seq, path, index, group, status, _ in records:
            key = (g, i, tu, req)
            if path == lookup[g]["id"]:
                require(status == "failed" and key not in pending, "shadow was not a unique miss")
                pending[key] = (int(seq), int(event), int(index), group)
    with gzip.open(report / "requests.csv.gz", "rt", newline="", encoding="utf-8") as stream:
        for r in csv.DictReader(stream):
            g, i, tu, req = (r[k] for k in ("graph", "ordinal", "tu", "request"))
            found = pending.pop((g, i, tu, req), None)
            if found:
                seq, event, index, group = found
                require(r["op"] == "include" and seq + 1 < int(r["candidates"])
                        and int(r["target"]) == lookup[g]["target"] and r["status"] in ("entered", "once", "guard"),
                        "shadow does not precede the registered fallback")
                evidence[g].append({
                    "key": f"{g}-{int(i):04d}", "tu": int(tu), "owner": int(r["owner"]),
                    "line": int(r["line"]), "name": r["name"], "request": int(req),
                    "event": event, "sequence": seq, "index": index, "group": group, "fallback": r["status"],
                })
    require(not pending and all(evidence.values()) and set(evidence) == set(lookup), "missing shadow witness")
    return evidence


def real_changes(args, files, paths, actions, closure, schedule):
    roots = {"n2": args.blood / "CXC", "x1": args.blood / "CX"}
    archived = {}
    for graph, rows in actions.items():
        cwd, = {a["cwd"] for a in rows.values()}
        archived[graph] = PurePosixPath(cwd).parent if graph == "n2" else PurePosixPath(cwd)

    def identify(g, rel):
        path = str(archived[g] / rel)
        matches = [f for f in files[g].values() if path in f["aliases"]]
        require(len(matches) == 1, f"unregistered physical input {rel}")
        row = matches[0]
        data = read(roots[g] / rel, row["sha256"], row["bytes"])
        return row, data

    def scenario(g, file, keys, change):
        affected = closure(actions[g], keys, "dependents")
        require(set(keys) <= set(file["consumers"]), "edit not bound to original input")
        return {"graph": g, "originalPhysical": file["physical"], "change": change,
                "observedActions": sorted(keys), "withDownstream": affected,
                "includingPrerequisites": schedule(actions[g], affected), "submit": "all"}

    plans = {}
    for g, kind, rel, old, new in EDITS:
        file, data = identify(g, rel)
        plans[g + "." + kind] = scenario(g, file, file["consumers"], patch(rel, data, old, new))
    lookup = {}
    for g, (rel, fallback) in SHADOW.items():
        path = str(archived[g] / rel)
        candidate, = [r for r in paths[g].values() if r["spelling"] == path]
        require(not candidate["physical"] and not os.path.lexists(roots[g] / rel), "shadow already present")
        file, _ = identify(g, fallback)
        lookup[g] = {"id": candidate["path"], "target": file["physical"]}
    for g, witnesses in read_shadows(args.report, lookup).items():
        rel, fallback = SHADOW[g]
        file = files[g][str(lookup[g]["target"])]
        relative = os.path.relpath(fallback, str(PurePosixPath(rel).parent)).replace(os.sep, "/")
        content = (f'#pragma once\n#include "{relative}"\n'
                   f'namespace cx_h3_{g} {{ inline constexpr int priority = 17; }}\n')
        plans[g + ".missing-candidate-insert"] = {
            **scenario(g, file, {r["key"] for r in witnesses}, patch(rel, None, None, content)),
            "witnesses": witnesses, "fallback": fallback, "fallbackSha256": file["sha256"],
        }
    return plans


def build_shape(shape, n):
    """Return sources, a single-header edit and independent expected values / include counts."""
    require(shape in SHAPES and n in WIDTHS, "unexpected growth point")
    sources = {"early/.empty": "", "late/priority.hpp": "#pragma once\ninline constexpr int priority = 1;\n"}
    edited = None

    def header(filename, body, change=False):
        nonlocal edited
        path = "include/" + filename
        sources[path] = body
        if change:
            require(edited is None, "not a single-header edit")
            edited = patch(path, body.encode(), "+ 7;", "+ 11;")

    def inc(path):
        return f'#include "{path}.hpp"\n'

    if shape == "fanout":
        for i in range(1, 2 * n):
            expr = f"v{i * 2} + v{i * 2 + 1}" if i < n else f"{i - n} + 7"
            children = inc(f"node{i * 2}") + inc(f"node{i * 2 + 1}") if i < n else ""
            header(f"node{i}.hpp", f"#pragma once\n{children}inline constexpr int v{i} = {expr};\n", i == n)
        root, result = "node1", "v1"
        value, requests, enters, unique = n * (n - 1) // 2 + 7 * n, 2 * n, 2 * n, 2 * n
    elif shape == "diamond":
        for i in range(n + 1):
            children = ""
            if i:
                for arm, k in (("left", 1), ("right", 2)):
                    header(f"{arm}{i}.hpp", inc(f"stage{i - 1}") + f"inline constexpr int {arm}{i} = v{i - 1} + {k};\n")
                    children += inc(f"{arm}{i}")
            expr = f"left{i} + right{i} - v{i - 1}" if i else "0 + 7"
            body = f"{children}inline constexpr int v{i} = {expr};\n"
            guard = f"H3_STAGE_{i}"
            header(f"stage{i}.hpp", f"#ifndef {guard}\n#define {guard}\n{body}#endif\n", i == 0)
        root, result = f"stage{n}", f"v{n}"
        value, requests, enters, unique = 7 + 3 * n, 4 * n + 2, 3 * n + 2, 3 * n + 2
    elif shape == "repeat":
        header("value.inc", "inline constexpr int H3_SLOT = H3_INDEX + 7;\n", True)
        body = "".join(f'#define H3_SLOT v{i}\n#define H3_INDEX {i}\n#include "value.inc"\n'
                       '#undef H3_SLOT\n#undef H3_INDEX\n' for i in range(n))
        header("root.hpp", body + "inline constexpr int answer = " + " + ".join(f"v{i}" for i in range(n)) + ";\n")
        root, result = "root", "answer"
        value, requests, enters, unique = n * (n - 1) // 2 + n * 7, n + 2, n + 2, 3
    else:
        # The two macro configurations share one program. Keep their constants TU-local.
        body = ""
        for i in range(n):
            for arm, delta in (("on", 7), ("off", 13)):
                header(f"{arm}{i}.hpp", f"static constexpr int v{i} = {i} + {delta};\n", not i and arm == "on")
            body += f'#if H3_ACTIVE\n#include "on{i}.hpp"\n#else\n#include "off{i}.hpp"\n#endif\n'
        header("root.hpp", body + "static constexpr int answer = " + " + ".join(f"v{i}" for i in range(n)) + ";\n")
        root, result = "root", "answer"
        value, requests, enters, unique = n * (n - 1) // 2 + 7 * n, n + 2, n + 2, n + 2

    actions = []
    for i in range(UNITS):
        src = f"unit{i}.cpp"
        sources[src] = (f'#include <priority.hpp>\n#include "{root}.hpp"\n'
                        f'extern "C" int h3_unit_{i}() {{ return {result} + priority + {i}; }}\n')
        flags = ["--backend=native", "--target=linux", "--compile-device=cpu", "-std=c++29", "-O0",
                 "-ffreestanding", "-nostdinc", "-nostdinc++", "-Iearly", "-Ilate", "-Iinclude"]
        active = shape != "branch" or bool(i % 2)
        if shape == "branch":
            flags.append(f"-DH3_ACTIVE={int(active)}")
        base = value + (0 if active else n * 6) + 1 + i
        expected = {"base": base, "single-header": base + int(active) * (4 * n if shape == "repeat" else 4),
                    "single-implementation": base + (9 if i == 0 else 0), "missing-candidate-insert": base + 16}
        actions.append({"source": src, "flags": flags, "symbol": f"h3_unit_{i}", "expected": expected})
    changes = {
        "single-header": edited,
        "single-implementation": patch("unit0.cpp", sources["unit0.cpp"].encode(), "+ priority + 0;", "+ priority + 9;"),
        "missing-candidate-insert": patch("early/priority.hpp", None, None,
                                          "#pragma once\ninline constexpr int priority = 17;\n"),
    }
    return sources, {
        "shape": shape, "width": n, "actions": actions, "changes": changes,
        "perAction": {"requests": requests, "entries": enters, "uniqueIncluded": unique,
                      "repeats": enters - unique, "protectedSkips": requests - enters},
    }


def generate(directory):
    matrix = {}
    for shape in SHAPES:
        for n in WIDTHS:
            name = f"{shape}-{n:02d}"
            sources, matrix[name] = build_shape(shape, n)
            for rel, source in sources.items():
                path = directory / name / rel
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_bytes(source.encode())
    (directory / "index.json").write_bytes((json.dumps(matrix, sort_keys=True, indent=2) + "\n").encode())
    return {"shapes": SHAPES, "widths": WIDTHS, "points": len(matrix), "unitsPerPoint": UNITS,
            "actions": len(matrix) * UNITS, "growthOnly": True}


def replace_file(workspace, change, restore):
    rel = PurePosixPath(change["path"])
    require(not rel.is_absolute() and ".." not in rel.parts and rel.name, "invalid edit path")
    require(workspace.is_dir() and not workspace.is_symlink(), "expected a private source copy")
    parent = workspace
    for name in rel.parts[:-1]:
        parent = parent / name
        require(not parent.is_symlink(), "refusing symlinked parent")
    target = workspace / rel
    old, new = change["old"], change["new"]
    before, after = change["beforeSha256"], change["afterSha256"]
    if restore:
        before, after, old, new = after, before, new, old
    if before is None:
        require(not os.path.lexists(target), "candidate is already present")
        data, mode = new.encode(), 0o644
    else:
        source = read(target, before)
        require(target.stat().st_nlink == 1, "edit a private copy, not a hard link")
        if after is None:
            target.unlink()
            return
        require(source.count(old.encode()) == 1, "ambiguous source")
        data, mode = source.replace(old.encode(), new.encode()), stat.S_IMODE(target.stat().st_mode)
    require(digest(data) == after, "wrong edited digest")
    parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=parent, prefix=".h3-") as temp:
        staged = Path(temp) / "next"
        staged.write_bytes(data)
        staged.chmod(mode)
        if before is None:
            os.link(staged, target)
        else:
            staged.replace(target)


def edit(registry, workspace, case, restore):
    require(not workspace.resolve().is_relative_to(registry.resolve()), "copy the registered sample before editing")
    if case.startswith("synthetic."):
        _, point, mutation = case.split(".")
        generated = json.loads(read(registry / "synthetic/index.json"), object_pairs_hook=fields)
        change = generated[point]["changes"][mutation]
    else:
        entry = json.loads(read(registry / "changes.json"), object_pairs_hook=fields)[case]
        if "fallback" in entry:
            read(workspace / entry["fallback"], entry["fallbackSha256"])
        change = entry["change"]
    replace_file(workspace, change, restore)
