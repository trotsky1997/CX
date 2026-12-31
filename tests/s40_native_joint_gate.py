#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Verify the ordinary S40 Linux joint evidence on the original workspaces."""
import argparse
import json
import os
from pathlib import Path
import sys
import tempfile

sys.dont_write_bytecode = True
import s40_native_cx_g6_products as projects
import s40_native_cx_self_use as self_use
from s40_native_physical_bindings import audit
from s40_native_generation_evidence import verify_material
from native_bootstrap_evidence import (
    digest, dual_receipt, option, profile, read_json, regular, require,
)

SCHEMA = "cx.s40-native-joint.v1"
ROLES = ("cxc_receipt", "cx_receipt", "self_use", "cxc_products", "cx_products")
ERRORS = (OSError, ValueError, RuntimeError, KeyError, TypeError, IndexError,
          ImportError, AttributeError, AssertionError)


def parser(*, partial=False):
    p = argparse.ArgumentParser(description=__doc__)
    for key in ROLES:
        p.add_argument("--" + key.replace("_", "-"), type=Path, required=not partial or key == ROLES[0])
    p.add_argument("--cxc-root", type=Path, default=Path(__file__).resolve().parents[2] / "CXC",
                   help="trusted checkout with the CXC dev/tests validators, default sibling CXC")
    return p


def evidence(paths):
    result = {}
    seen = set()
    for role, path in paths.items():
        current = regular(path, role)
        st = current.stat()
        key = (st.st_dev, st.st_ino)
        require(current == path and key not in seen, "aliased joint evidence")
        seen.add(key)
        result[role] = {"path": str(path), "device": st.st_dev, "inode": st.st_ino,
                        "bytes": st.st_size, "sha256": digest(path)}
    return result


def compiler_module_rows(report):
    """Bind the N2 module suite's retained compile logs to its physical objects."""
    suite, = (case for case in report["tests"] if case["name"] == "cx_modules")
    driver = report["driver"]
    launcher = [option(suite["argv"], "--runner")] if "--runner" in suite["argv"] else []
    expected = {"--backend": "native", "--target": "linux", "--compile-device": "cpu",
                "-std": "c++29", "--sysroot": str(Path(driver).parents[1] / "sysroot"),
                "--sdk-component": "freestanding-runtime"}
    pending = {unit["object"]: unit for unit in suite["compiled"]}
    require(len(pending) == len(suite["compiled"]), "duplicate N2 module suite object")
    rows = []
    for action in suite["actions"]:
        argv = action["argv"]
        if not argv or ("-c" not in argv and not any(a.startswith("--module-") for a in argv)):
            continue
        obj = option(argv, "-o")
        require(obj in pending, "N2 module compile has no unique object")
        unit = pending.pop(obj)
        require(action["exitCode"] == 0 and argv[:len(launcher) + 1] == [*launcher, driver] and
                all(option(argv, key) == value for key, value in expected.items()) and
                "-ffreestanding" in argv and "-c" in argv and option(argv, "-c") == unit["source"] and
                option(argv, "--dependency-facts") == unit["inputs"], "unbound N2 module compile")
        rows.append({"argv": argv, "object": obj, "objectBytes": unit["bytes"],
                     "source": unit["source"], "dependencyFacts": unit["inputs"]})
    require(not pending, "N2 module suite object lacks its compile action")
    return rows


def compiler_product_check(root, report, receipt):
    # Choose code exclusively from the operator's trusted checkout. Receipt
    # paths identify inputs to validation and must never select Python code.
    directory = (root / "dev/tests").resolve(strict=True)
    name = "native_s40_n2_products_cli"
    implementation = regular(directory / (name + ".py"), "CXC product verifier")
    sys.path.insert(0, str(directory))
    try:
        import native_s40_n2_products_cli as check
        require(Path(check.__file__).resolve() == implementation, "different CXC product verifier loaded")
        require(check.verify_products(report, receipt) is True, "CXC product evidence rejected")
    finally:
        sys.path.pop(0)
    # The product test includes an independent consumer outside the cold
    # production graph. Reuse the same BMI reader on its real compile logs.
    rows = compiler_module_rows(report)
    modules, _ = audit(sorted(rows, key=lambda row: not any(
        flag.startswith("--module-provider=") for flag in row["argv"])))
    require(any(item[2] for item in modules) and any(item[2] is None and item[3] for item in modules),
            "N2 tests lack a verified module and its consumer")


def compiler_profile(cxc):
    require(profile(cxc, "cxc") == (2, "S40") and cxc["status"] == "accepted"
            and cxc["sdkComponent"] == "freestanding-runtime" and cxc["blockedAt"] is None,
            "expected completed ordinary CXC v2 evidence")
    n1 = regular(cxc["generation1"]["installedDriver"], "installed N1")
    n2 = regular(cxc["generation2"]["installedDriver"], "installed N2")
    require(cxc["generation2"]["producer"] == str(n1) and not n2.samefile(n1)
            and not n2.samefile(cxc["seedCompiler"]), "expected distinct N1 and N2 generations")
    return n2


def cross_project_inputs(compiler, cold):
    """Compare CX inputs used by N2 tests with the canonical X1 checkout."""
    tested = Path(compiler["cxRoot"]).resolve(strict=True)
    actual = Path(cold["sourceRoot"]).resolve(strict=True)
    checked = set()
    for case in compiler["tests"]:
        if "--cx-root" not in case["argv"]:
            continue
        require(option(case["argv"], "--cx-root") == str(tested), "mismatched CX test root")
        sources = set()
        for unit in case["compiled"]:
            for entry in read_json(unit["inputs"])["inputs"]:
                path = Path(entry["path"])
                if not path.is_relative_to(tested):
                    continue
                name = path.relative_to(tested)
                source = regular(actual / name, "CX product test input")
                require(source == actual / name and digest(source) == entry["sha256"],
                        f"N2 tests and X1 use different CX input: {name}")
                sources.add(name)
        require(sources, f"no CX source verified for {case['name']}")
        checked.update(sources)
    require(checked, "no CX inputs in compiler product tests")
    return len(checked)


def bind(paths, identities, docs):
    # Check all cross-receipt references before traversing large input sets.
    # Only the full validators below can establish that a receipt is valid.
    n2 = compiler_profile(docs["cxc_receipt"])
    cold = docs["cx_receipt"]
    require(profile(cold, "cx") == (2, "S40") and cold["status"] in ("accepted", "produced")
            and cold["fullProductAccepted"] is True and cold["seedCompiler"] == str(n2),
            "CX must be a complete product of this N2")
    x1 = regular(cold["nativeClosure"]["link"]["output"], "cold X1")
    require(not x1.samefile(cold["seedCx"]), "X1 aliases the scheduler seed")
    own, compiler, application = (docs[role] for role in ROLES[2:])
    for field, role in (("cx", "cx_receipt"), ("cxc", "cxc_receipt")):
        require(own[field + "Receipt"] == application[field + "Receipt"] == str(paths[role])
                and own[field + "Sha256"] == identities[role]["sha256"],
                f"self-use or product tests belong to another {field} receipt")
    require(own["stage"] == "S40" and own["status"] == "accepted" and
            own["fullRegeneration"] is False and own["x1"] == application["x1"] == str(x1),
            "missing self-use or inconsistent cold product")
    require(compiler["receipt"] == str(paths["cxc_receipt"]) and
            compiler["driver"] == application["n2"] == str(n2), "different compiler under test")
    for doc in (compiler, application):
        require(doc["stage"] == "S40" and doc["target"] == "linux-x64" and doc["device"] == "cpu"
                and doc["accepted"] is True and doc["tests"], "missing ordinary Linux product tests")
    return n2, x1


def load(args):
    paths = {role: regular(getattr(args, role).absolute(), role) for role in ROLES}
    identity = evidence(paths)
    docs = {role: read_json(path) for role, path in paths.items()}
    return paths, identity, docs


def verify(args):
    paths, identity, docs = load(args)
    n2, x1 = bind(paths, identity, docs)
    cold = docs["cx_receipt"]
    dual = dual_receipt(docs["cxc_receipt"], cold)
    require(dual["accepted"] is True and dual["stage"] == "S40" and
            dual["products"][0]["finalCompiler"] == str(n2), "dual bootstrap rejected")
    generations = verify_material(docs["cxc_receipt"])
    closure = cold["nativeClosure"]
    modules, shared = audit(closure["attempts"], closure["link"])
    require(modules and any(row[3] for row in modules) and shared, "missing physical module or shared evidence")
    own = self_use.verify_self_use(paths["self_use"], paths["cx_receipt"], paths["cxc_receipt"],
                                   verify_cold=False)
    require(own["status"] == "accepted" and own["x1"] == str(x1) and own["steps"] > 0
            and own["fullRegeneration"] is False, "self-use failed or claims a fresh generation")
    compiler_product_check(args.cxc_root, docs["cxc_products"], paths["cxc_receipt"])
    source_count = cross_project_inputs(docs["cxc_products"], cold)
    app = docs["cx_products"]
    require(projects.verify_products(app, paths["cxc_receipt"], paths["cx_receipt"]) is True,
            "CX product evidence rejected")
    require(self_use.TEST == projects.SELF_USE and projects.SELF_USE not in app["tests"],
            "mismatched or double-counted project test")
    selected = sorted([projects.SELF_USE, *app["tests"]])
    omitted = sorted(set(app["selection"]) - set(selected))
    require(evidence(paths) == identity, "changed joint inputs during validation")
    return {
        "schema": SCHEMA, "status": "accepted", "accepted": True,
        "stage": "S40", "mode": "ordinary-native", "target": "linux-x64", "device": "cpu",
        "inputs": identity, "driver": str(n2), "x1": str(x1), "selfUse": own,
        "compilerGenerations": [g["installedDriver"] for g in dual["products"][0]["generations"]],
        "compilerPhysical": generations,
        "compilerSourcesPerGeneration": docs["cxc_receipt"]["sourceCount"],
        "cxColdCompiles": len(closure["attempts"]),
        "physical": {"moduleActions": len(modules), "importEdges": sum(len(row[3]) for row in modules),
                     "dynamicImports": len(shared[1][2]), "cxInputsInCompilerTests": source_count},
        "compilerSuites": [case["name"] for case in docs["cxc_products"]["tests"]],
        "cxSelectedProjects": selected, "cxUnselectedProjects": omitted,
    }


def publish(path, result):
    # Install a complete new record without overwriting any prior evidence.
    path.parent.mkdir(parents=True, exist_ok=True)
    fd, temp = tempfile.mkstemp(dir=path.parent, prefix=".joint-")
    try:
        with os.fdopen(fd, "w", encoding="utf-8") as out:
            json.dump(result, out, indent=2)
            out.write("\n")
        os.link(temp, path)
    finally:
        os.unlink(temp)


def main():
    p = parser()
    p.add_argument("--output", required=True, type=Path, help="fresh JSON output")
    args = p.parse_args()
    try:
        result = verify(args)
    except ERRORS as exc:
        result = {"schema": SCHEMA, "status": "blocked", "accepted": False,
                  "reason": f"{type(exc).__name__}: {exc}"}
    try:
        publish(args.output, result)
    except OSError as exc:
        print(f"cannot publish joint evidence: {exc}", file=sys.stderr)
        return 1
    print(result["status"], result.get("reason", str(args.output)))
    return 0 if result["accepted"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
