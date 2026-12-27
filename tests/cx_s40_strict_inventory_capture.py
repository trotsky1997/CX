#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Development-only scoped action manifest capture. Never runs Make/Ninja/CXC."""
import argparse
from collections import Counter
import json
import os
from pathlib import Path
import re
import time

SCHEMA = "cx.strict.inventory-manifest.v1"
PRODUCER = "s40-development-configured-action-capture.v1"
MAX_ACTIONS = 4096
ID = re.compile(r"[A-Za-z0-9_./+-]+")
VAR = re.compile(r"[A-Za-z_][A-Za-z0-9_]*")
ASSIGN = re.compile(r"([A-Za-z_][A-Za-z0-9_]*)\s*(:=|\+=)\s*(.*)")
COMPILER = re.compile(r"(?:CXX|C|CUDA|ASM|OBJC|OBJCXX)_COMPILER__(.+)")


def require(ok, reason):
    if not ok:
        raise ValueError(reason)


def root(path):
    p = Path(path)
    require(p.is_absolute() and p.resolve(strict=True) == p and p.is_dir(),
            "root must be an existing canonical directory")
    return p


def regular(path, limit=None):
    require(path.is_file() and not path.is_symlink(), f"missing/nonregular recorded input: {path}")
    n = path.stat().st_size
    require(n > 0 and (limit is None or n <= limit), f"invalid input extent: {path}")
    return n


def read(path, limit):
    regular(path, limit)
    before = path.stat()
    with path.open("rb") as f:
        data = f.read(limit + 1)
    after = path.stat()
    identity = lambda st: (st.st_dev, st.st_ino, st.st_size, st.st_mtime_ns)
    require(len(data) <= limit and len(data) == before.st_size and identity(before) == identity(after)
            and not path.is_symlink(), f"input changed during capture: {path}")
    return data.decode("utf-8").replace("\r\n", "\n")


def safe_id(value):
    return (bool(ID.fullmatch(value)) and not value.startswith("/")
            and all(p not in ("", ".", "..") for p in value.split("/")))


def make_match(pattern, word):
    require(pattern.count("%") <= 1, "unsupported source-set pattern")
    if "%" not in pattern:
        return pattern == word
    left, right = pattern.split("%")
    return word.startswith(left) and word.endswith(right) and len(word) >= len(left) + len(right)


def expand(expression, values):
    # Exact source-set vocabulary only; no make/shell/functions outside
    # the three list operators used by the observed source-set.
    for _ in range(4096):
        start = expression.rfind("$(")
        if start < 0:
            require("$" not in expression, "unsupported source-set expansion")
            require(len(expression) <= 1024 * 1024, "source-set expansion limit")
            return expression
        stop = expression.find(")", start)
        require(stop >= 0, "unclosed source-set expansion")
        term = expression[start + 2:stop]
        if VAR.fullmatch(term):
            require(term in values, f"unbound source-set variable: {term}")
            replacement = values[term]
        elif term.startswith("addprefix "):
            pair = term[len("addprefix "):].split(",", 1)
            require(len(pair) == 2 and pair[0] and not any(c.isspace() for c in pair[0]),
                    "unsupported addprefix form")
            replacement = " ".join(pair[0] + word for word in pair[1].split())
        elif term.startswith("filter-out "):
            pair = term[len("filter-out "):].split(",", 1)
            require(len(pair) == 2, "unsupported filter-out form")
            patterns = pair[0].split()
            replacement = " ".join(word for word in pair[1].split()
                                   if not any(make_match(pattern, word) for pattern in patterns))
        elif term.startswith("sort "):
            replacement = " ".join(sorted(set(term[len("sort "):].split())))
        else:
            raise ValueError(f"unsupported source-set expression: {term}")
        expression = expression[:start] + replacement + expression[stop + 1:]
        require(len(expression) <= 1024 * 1024, "source-set expansion limit")
    raise ValueError("source-set expansion count limit")


def source_sets(text):
    values = {}
    for raw in re.sub(r"\\\n[ \t]*", " ", text).splitlines():
        line = raw.split("#", 1)[0].strip()
        if not line:
            continue
        match = ASSIGN.fullmatch(line)
        require(match is not None, "unsupported source-set statement")
        key, op, expr = match.groups()
        value = expand(expr, values)
        if op == "+=":
            require(key in values, f"append to unknown source-set variable: {key}")
            values[key] += " " + value
        else:
            values[key] = value
    def ids(key):
        require(key in values, f"missing source-set list: {key}")
        rows = values[key].split()
        require(rows and len(rows) <= MAX_ACTIONS and all(safe_id(x) for x in rows)
                and len(rows) == len(set(rows)), f"invalid or duplicate source-set ID: {key}")
        return rows
    engine = ids("CXC_NATIVE_SOURCE_IDS")
    targets = ids("FRONTEND_SOURCE_SET_TARGETS")
    subtools = {target: ids("FRONTEND_OBJ_BASENAMES_" + target) for target in targets}
    require(subtools.get("cppgm") == engine, "cxc engine differs from cppgm source-set")
    return engine, subtools


def first_dep(text):
    lines = re.sub(r"\\\n[ \t]*", " ", text).splitlines()
    require(bool(lines), "missing .d target/source")
    first = lines[0]
    left, separator, right = first.partition(":")
    fields = right.split()
    require(separator and left and len(left.split()) == 1 and fields
            and "\\" not in left and "\\" not in fields[0]
            and safe_id(fields[0]), "unsupported first .d target/source")
    return left, fields[0]


def manifest(project, kind, target, authority, actions, declared, notes):
    require(len(actions) <= MAX_ACTIONS and len(declared) <= MAX_ACTIONS, "action row limit")
    require(len({r["id"] for r in actions}) == len(actions), "duplicate action ID")
    require(len({r["output"] for r in actions}) == len(actions), "duplicate action output")
    sources = {r["source"] for r in actions if r["classification"] == "project-source"}
    return {"schema": SCHEMA, "producer": PRODUCER, "project": project,
            "scopeKind": kind, "target": target, "capturedUnixNs": time.time_ns(),
            "authority": authority, "currentFullProductComplete": False,
            "configuredClosureComplete": True,
            "actions": actions, "declaredUnconfigured": declared, "unclassifiedActions": [],
            "counts": {"compileActions": len(actions), "distinctProjectSources": len(sources),
                       "classifications": dict(sorted(Counter(r["classification"] for r in actions).items())),
                       "targetCategories": dict(sorted(Counter(r["category"] for r in actions).items())),
                       "uncoveredSourceActions": sum(r["coverage"] == "uncovered-action" for r in actions),
                       "unknownActionCoverage": sum(r["coverage"] == "unknown" for r in actions),
                       "declaredUnconfigured": len(declared), "unclassifiedActions": 0,
                       "unknownUnclassifiedCoverage": 0},
            "typedProofDemandDenominator": None, "currentProof": False,
            "fullStrict": False, "finalAdmission": False, "notes": notes}


def cxc_capture(configured, canonical):
    configured, canonical = root(configured), root(canonical)
    dev = configured / "source/dev"
    obj = configured / "obj/dev"
    dp = obj / ".d"
    source_set, canonical_set = dev / "frontend_source_sets.mk", canonical / "dev/frontend_source_sets.mk"
    makefile = dev / "Makefile"
    make = read(makefile, 1024 * 1024)
    # Exact current cxc target contract, not an arbitrary Make evaluator.
    for line in ("CXC_ENGINE_OBJS = $(addprefix $(OBJDIR)/,$(addsuffix .o,$(CXC_NATIVE_SOURCE_IDS)))",
                 "CXC_ENTRY_OBJS = $(OBJDIR)/entry/cxc.o $(OBJDIR)/entry/cxc_native.o",
                 "cxc: $(CXC_ENTRY_OBJS) $(CXC_ENGINE_OBJS) $(CXC_RESOURCE) $(TOOLCHAIN_STAMP)"):
        require(make.splitlines().count(line) == 1, "configured cxc target contract changed")
    engine, subtools = source_sets(read(source_set, 1024 * 1024))
    declared, canonical_subtools = source_sets(read(canonical_set, 1024 * 1024))
    entries = {"entry/cxc": "cxc.cpp", "entry/cxc_native": "cppgm.cpp"}
    expected = dict((i, "src/" + i + ".cpp") for i in engine)
    require(not set(expected) & set(entries), "entry overlaps engine")
    expected.update(entries)
    rows = []
    files = sorted(dp.rglob("*.d"))
    require(0 < len(files) <= MAX_ACTIONS, "configured dependency row limit")
    seen = set()
    for f in files:
        identity = f.relative_to(dp).with_suffix("").as_posix()
        require(identity in expected and identity not in seen, f"unexpected/duplicate configured .d: {identity}")
        output = obj / (identity + ".o")
        target, source = first_dep(read(f, 1024 * 1024))
        require(target == str(output) and source == expected[identity], f"configured source/object mismatch: {identity}")
        source_path = dev / source
        rows.append({"id": "cxc/" + identity, "target": "cxc", "category": "entry" if identity in entries else "engine",
                     "classification": "project-source", "source": str(source_path), "sourceBytesObserved": regular(source_path),
                     "output": str(output), "objectBytesObserved": regular(output),
                     "dependency": str(f), "dependencyBytesObserved": regular(f),
                     "actionState": "configured-object-and-dependency-observed",
                     "coverage": "uncovered-action", "context": {"configuration": "configured-maintenance",
                         "compilerFlagsKnown": False, "proofContextKnown": False}})
        seen.add(identity)
    require(seen == set(expected), f"configured .d membership mismatch: missing {sorted(set(expected) - seen)}")
    objects = {x.relative_to(obj).with_suffix("").as_posix() for x in obj.rglob("*.o")}
    require(objects == seen, "configured .o membership differs from .d")
    require(set(engine) <= set(declared), "canonical/configured engine removal requires reconciliation")
    additions = []
    for identity in sorted(set(declared) - set(engine)):
        source = canonical / "dev/src" / (identity + ".cpp")
        additions.append({"id": "cxc/" + identity, "target": "cxc", "category": "engine",
                          "classification": "project-source", "source": str(source),
                          "sourceBytesObserved": regular(source), "actionState": "declared-unconfigured",
                          "coverage": "unknown"})
    out = manifest("CXC", "configured-maintenance", "cxc",
                   {"sourceSet": str(source_set), "sourceSetBytes": regular(source_set),
                    "canonicalSourceSet": str(canonical_set), "canonicalSourceSetBytes": regular(canonical_set),
                    "targetMakefile": str(makefile), "targetMakefileBytes": regular(makefile),
                    "dependencyDirectory": str(dp), "objectDirectory": str(obj),
                    "configuredSourceRoot": str(dev), "canonicalSourceRoot": str(canonical / "dev")},
                   rows, additions, ["Exact configured cxc closure; not current full Native product or proof.",
                    "Canonical unconfigured source roles separate; subtool counts overlap, never sum."])
    out["declaredCanonicalSourceActions"] = len(declared) + len(entries)
    out["subtoolSourceSetCounts"] = {name: {"configured": len(ids), "canonical": len(canonical_subtools[name])}
                                     for name, ids in subtools.items()}
    return out


def ninja_tokens(line, workdir=None):
    tokens, token = [], ""
    i = 0
    while i < len(line):
        ch = line[i]
        if ch == "$":
            # The only unescaped variable used by the actual configured
            # graph's build edges: exact recorded CMake working directory.
            literal = "$" + "{cmake_ninja_workdir}"
            if workdir is not None and line.startswith(literal, i):
                token += workdir
                i += len(literal)
                continue
            require(i + 1 < len(line) and line[i + 1] in "$ :", "unsupported Ninja path expansion")
            token += line[i + 1]
            i += 2
            continue
        if ch.isspace() or ch == ":":
            if token:
                tokens.append(token)
                token = ""
            if ch == ":":
                tokens.append(":")
        else:
            token += ch
        i += 1
    if token:
        tokens.append(token)
    return tokens


def ninja_graph(text, expected_workdir=None):
    records, by_output = [], {}
    current = None
    lines = re.sub(r"\$\n[ \t]*", "", text).splitlines()
    prefix = "cmake_ninja_workdir = "
    declarations = [line[len(prefix):] for line in lines if line.startswith(prefix)]
    # Caller binds this to the actual canonical historical build root;
    # the recorded declaration must be unique and byte-identical.
    if expected_workdir is not None:
        require(declarations == [expected_workdir], "missing, duplicate or mismatched recorded Ninja workdir")
    else:
        require(not declarations, "no explicit historical Ninja workdir")
    for line in lines:
        if line.startswith("build "):
            fields = ninja_tokens(line[len("build "):], expected_workdir)
            require(fields.count(":") == 1, "invalid Ninja build edge")
            sep = fields.index(":")
            outputs = [x for x in fields[:sep] if x != "|"]
            require(outputs and len(outputs) == len(set(outputs)) and sep + 1 < len(fields), "invalid Ninja outputs")
            rest = fields[sep + 1:]
            rule, deps = rest[0], [x for x in rest[1:] if x not in ("|", "||", "|@")]
            # First prerequisite on compiler edges is the actual source;
            # explicit separators do not themselves encode actions.
            source = rest[1] if len(rest) > 1 and rest[1] not in ("|", "||", "|@") else None
            current = {"outputs": outputs, "rule": rule, "dependencies": deps, "source": source, "fields": {}}
            records.append(current)
            require(len(records) <= 65536, "Ninja edge budget")
            for output in outputs:
                require(output not in by_output, f"duplicate Ninja output: {output}")
                by_output[output] = len(records) - 1
        elif current is not None and line.startswith("  "):
            key, sep, value = line.strip().partition(" = ")
            if sep and key in ("CONFIG", "FLAGS", "DEFINES", "INCLUDES"):
                require(key not in current["fields"], "duplicate Ninja compiler metadata")
                current["fields"][key] = value
        elif line and not line.startswith(" "):
            current = None
    return records, by_output


def ninja_closure(records, outputs, target):
    require(target in outputs, "missing Ninja root target")
    stack = [(outputs[target], False)]
    visiting, seen = set(), set()
    while stack:
        index, completed = stack.pop()
        if completed:
            visiting.remove(index)
            seen.add(index)
            continue
        if index in seen:
            continue
        require(index not in visiting, "cycle in configured Ninja closure")
        visiting.add(index)
        require(len(visiting) + len(seen) <= 65536, "Ninja closure budget")
        stack.append((index, True))
        for dependency in reversed(records[index]["dependencies"]):
            if dependency in outputs:
                stack.append((outputs[dependency], False))
    return [records[i] for i in sorted(seen)]


def recorded_path(base, name):
    # Historical graph identity only: no resolving or probing old source
    # paths on today's filesystem. Graph edges remain recorded strings.
    p = Path(name)
    return Path(os.path.normpath(str(p if p.is_absolute() else base / p)))


def cx_capture(build, source):
    build, source = root(build), Path(source)
    require(source.is_absolute() and os.path.normpath(str(source)) == str(source),
            "historical source root must be a recorded absolute path")
    ninja = build / "build.ninja"
    records, outputs = ninja_graph(read(ninja, 8 * 1024 * 1024), str(build) + "/")
    action_rows, unclassified = [], []
    closure = ninja_closure(records, outputs, "cx")
    for edge in closure:
        if not re.match(r"^(?:CXX|C|CUDA|ASM|OBJC|OBJCXX)_COMPILER", edge["rule"]):
            if edge["rule"] == "CUSTOM_COMMAND":
                # Reachable actual custom edges may themselves compile or
                # generate source. No command evaluation or inferred kind.
                unclassified.append({"id": "cx-custom/" + edge["outputs"][0], "target": "cx",
                    "classification": "unclassified-custom-command", "recordedRule": edge["rule"],
                    "recordedOutputAliases": edge["outputs"], "recordedFirstDependency": edge["source"],
                    "coverage": "unknown"})
            continue
        rule = COMPILER.fullmatch(edge["rule"])
        require(rule is not None and edge["source"] is not None, "unclassified compiler rule/source")
        require(len(edge["outputs"]) == 1, "unsupported multi-output compiler action")
        source_path = recorded_path(build, edge["source"])
        output = recorded_path(build, edge["outputs"][0])
        require(output.is_relative_to(build), "historical compiler output outside build")
        role = re.search(r"(?:^|/)CMakeFiles/([^/]+)\.dir/", edge["outputs"][0])
        config = edge["fields"].get("CONFIG")
        require(role is not None and config, "missing configured compiler target/configuration")
        target = role.group(1)
        require(rule.group(1) in (target + "_" + config, target + "_unscanned_" + config,
                                 target + "_scanned_" + config), "compiler rule/target identity mismatch")
        if output.suffix == ".gch" and source_path.is_relative_to(build):
            classification = "generated-pch"
        elif source_path.is_relative_to(source):
            part = source_path.relative_to(source).parts[0]
            classification = {"third_party": "third-party", "tests": "test", "examples": "example"}.get(part, "project-source")
        else:
            classification = "unknown"
        action_rows.append({"id": "cx/" + edge["outputs"][0], "target": "cx", "category": target,
                            "classification": classification, "source": str(source_path),
                            "output": str(output), "actionState": "historical-configured",
                            "coverage": "uncovered-action" if classification == "project-source" else "unknown",
                            "context": {"recordedRule": edge["rule"], "recordedFields": edge["fields"],
                                        "proofContextKnown": False}})
    require(action_rows, "empty historical compiler closure")
    out = manifest("CX", "historical-configured", "cx",
                    {"configuredNinja": str(ninja), "configuredNinjaBytes": regular(ninja),
                     "historicalBuildRoot": str(build), "historicalSourceRoot": str(source),
                     "rootTarget": "cx", "recordedEdges": len(records), "reachableEdges": len(closure)},
                    action_rows, [], ["Historical configured compiler-rule denominator only; not a regenerated current full graph.",
                         "Reachable custom commands are separate unclassified actions, not counted as known compiler rules.",
                         "No historical source or object content probed, no commands expanded or executed."])
    require(len(unclassified) <= MAX_ACTIONS and len({r["id"] for r in unclassified}) == len(unclassified),
            "unclassified action identity/row limit")
    out["unclassifiedActions"] = unclassified
    out["counts"]["unclassifiedActions"] = len(unclassified)
    out["counts"]["unknownUnclassifiedCoverage"] = len(unclassified)
    return out


def main():
    p = argparse.ArgumentParser(description=__doc__)
    for role in ("cxc-configured", "cxc-canonical", "cx-historical-build", "cx-historical-source", "out"):
        p.add_argument("--" + role, type=Path, required=True)
    a = p.parse_args()
    cxc = cxc_capture(a.cxc_configured, a.cxc_canonical)
    cx = cx_capture(a.cx_historical_build, a.cx_historical_source)
    out = a.out
    require(out.is_absolute() and out.parent.resolve(strict=True) == out.parent and not out.exists(),
            "capture output must be a new absolute directory")
    out.mkdir(mode=0o700)
    for name, data in (("cxc-configured.json", cxc), ("cx-historical.json", cx)):
        with (out / name).open("x", encoding="utf-8") as f:
            json.dump(data, f, indent=2)
            f.write("\n")


if __name__ == "__main__":
    main()
