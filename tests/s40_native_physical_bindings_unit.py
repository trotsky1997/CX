#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Deterministic fault replay against real BMI, dependency and ELF evidence."""
from copy import deepcopy
import hashlib
import json
import random

from s40_native_physical_bindings import (
    Decoder, EvidenceError, HEAP, collect, options, require, verify_dynamic, verify_graph,
)


def shrink(changes, fails):
    """Return a 1-minimal nonempty set that still exhibits the failure."""
    remaining = list(changes)
    while len(remaining) > 1:
        for pos in range(len(remaining)):
            subset = remaining[:pos] + remaining[pos + 1:]
            if fails(subset):
                remaining = subset
                break
        else:
            break
    return remaining


def expect_rejection(check, source, changes, seed, case, label):
    # The check must reject a well-shaped change to actual facts. A crash,
    # parser exception or missing file cannot count as a successful refusal.
    def accepted(selected):
        changed = deepcopy(list(source))
        for _, edit in selected:
            edit(changed)
        try:
            check(*changed)
        except EvidenceError:
            return False
        return True

    if accepted(changes):
        reduced = shrink(changes, accepted)
        raise AssertionError(json.dumps({"seed": seed, "case": case, "input": label,
                                         "minimalAcceptedEdits": [name for name, _ in reduced]}))


def edit_slot(path, value):
    def edit(data):
        target = data
        for key in path[:-1]:
            target = target[key]
        target[path[-1]] = value
    return edit


def corrupt_record(data):
    # Preserve the outer checksum. This change targets the first *imported*
    # record in a real provider BMI, which must still match the direct graph.
    reader = Decoder(data[2])
    reader.take(16)
    reader.field()
    reader.field()
    offset = reader.pos + 4
    raw = bytearray(reader.data)
    raw[offset] = ord('a') if raw[offset] != ord('a') else ord('b')
    data[2] = bytes(raw) + hashlib.sha256(raw).digest()


def module_cases(item, randomizer):
    data, deps, own, imports, exceptions = item
    edge = randomizer.randrange(len(imports))
    raw = data["imports"][edge]["bmi"]
    position = next(i for i, d in enumerate(deps["inputs"]) if d["path"] == raw)
    export = randomizer.randrange(len(data["exports"]))
    entry = data["exports"][export]
    start = [0, "exports", export]
    return [
        ("transitive-record", corrupt_record),
        ("wrong-source", edit_slot([0, "source"], raw)),
        ("unobserved-import", edit_slot([0, "imports", edge, "bmi"], raw + ".other")),
        ("reexport", edit_slot([0, "imports", edge, "reexport"], not data["imports"][edge]["reexport"])),
        ("import-id", edit_slot([1, "inputs", position, "sha256"], hashlib.sha256(own).hexdigest())),
        ("export-type", edit_slot(start + ["type"], entry["type"] + "*")),
        ("export-origin", edit_slot(start + ["line"], entry["line"] + 1)),
        ("exception-abi", edit_slot([4], not exceptions)),
        ("import-extent", edit_slot([0, "imports", edge, "bmiBytes"], len(own) + 1)),
        ("export-extent", edit_slot([0, "exportedNames"], len(data["exports"]) + 1)),
    ]


def shared_cases(item, randomizer):
    proof, (needed, path, imports) = item
    i = randomizer.choice([j for j, row in enumerate(imports) if row[0] in HEAP])
    name, _, version = imports[i]
    wrong = (proof["sharedImports"][i]["provider"] + 1) % len(needed) if len(needed) > 1 else 1

    def process_owner(data):
        # Keep the claimed provider table and loader metadata in agreement,
        # while substituting a real non-libc provider for a C allocation.
        data[0]["sharedImports"][i]["provider"] = wrong
        data[1][2][i] = (name, needed[wrong], version)

    def wrong_abi(data):
        data[0]["sharedImports"][i]["version"] = "GLIBC_2.0"
        data[1][2][i] = (name, "libc.so.6", "GLIBC_2.0")

    cases = [
        ("wrong-abi", wrong_abi),
        ("wrong-symbol", edit_slot([0, "sharedImports", i, "name"], name + "_other")),
        ("wrong-provider", edit_slot([0, "sharedImports", i, "provider"], wrong)),
        ("missing-import", edit_slot([0, "sharedImports"], proof["sharedImports"][:-1])),
        ("standalone-policy", edit_slot([0, "runtimeMappedAllocation"], True)),
        ("loader-directory", edit_slot([0, "sharedRuntimePath"], path + ".other")),
        ("provider-order", edit_slot([0, "sharedLibraries", 0, "soname"], needed[0] + ".other")),
    ]
    if len(needed) > 1:
        cases.append(("wrong-heap-owner", process_owner))
    return cases


def main():
    parser = options()
    parser.description = __doc__
    parser.add_argument("--seed", type=int, default=40729)
    parser.add_argument("--rounds", type=int, default=32)
    args = parser.parse_args()
    require(1 <= args.rounds <= 1024, "invalid replay bound")
    rng = random.Random(args.seed)
    modules, shared = collect(args)
    choices = [m for m in modules if m[2] and m[3]]
    require(not modules or choices, "need a provider that imports another real BMI")
    require(shrink([0, 1, 2, 3, 4], lambda xs: 1 in xs and 4 in xs) == [1, 4], "reducer failed")
    count = 0
    for step in range(args.rounds):
        groups = []
        if choices:
            item = rng.choice(choices)
            groups.append((verify_graph, item, module_cases(item, rng), item[0]["module"]))
        if shared:
            groups.append((verify_dynamic, shared, shared_cases(shared, rng), "shared"))
        for check, source, cases, label in groups:
            # Cover every single change first. Then sample independent edits
            # that do not overwrite or delete another mutation's input.
            if step < len(cases):
                selected = [cases[step]]
            else:
                if label == "shared":
                    cases = [x for x in cases if x[0] not in {"wrong-abi", "wrong-heap-owner", "missing-import"}]
                selected = rng.sample(cases, rng.randint(2, min(4, len(cases))))
            expect_rejection(check, source, selected, args.seed, step, label)
            count += 1
    print(json.dumps({"seed": args.seed, "rounds": args.rounds, "rejectedBindings": count}))


if __name__ == "__main__":
    main()
