#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Reject mixed or incomplete joint inputs using actual bootstrap receipts."""
from pathlib import Path
from tempfile import TemporaryDirectory

from s40_native_joint_gate import (
    ERRORS, ROLES, bind, compiler_module_rows, compiler_profile, compiler_product_check,
    cross_project_inputs, evidence, load,
    parser, publish, read_json, regular, require, verify,
)
from native_bootstrap_evidence import observe_cxc
from s40_native_generation_evidence import (
    archive_objects, installed, material, scalar_observations, verify_material,
)


def rejected(action):
    try:
        action()
    except ERRORS:
        return
    raise AssertionError("incorrect evidence was accepted")


def tamper(check, record, field, replacement):
    original = record[field]
    require(original != replacement, f"ineffective test mutation: {field}")
    record[field] = replacement
    try:
        rejected(check)
    finally:
        record[field] = original


def check_archive(path):
    """Retain all member offsets and every export, but switch two owners."""
    require(archive_objects(path)[0] >= 2, "expected a multi-member SDK archive")
    blob = bytearray(path.read_bytes())
    count = int.from_bytes(blob[68:72], "big")
    index_end = 72 + count * 4
    offset = next(i for i in range(76, index_end, 4) if blob[i:i + 4] != blob[72:76])
    with TemporaryDirectory() as tmp:
        copy = Path(tmp) / "mutated.a"
        blob[72:76], blob[offset:offset + 4] = blob[offset:offset + 4], blob[72:76]
        copy.write_bytes(blob)
        rejected(lambda: archive_objects(copy))
        blob = bytearray(path.read_bytes())
        blob[index_end] ^= 1
        copy.write_bytes(blob)
        rejected(lambda: archive_objects(copy))


def check_module_actions(report):
    check = lambda: compiler_module_rows(report)
    check()
    suite, = (case for case in report["tests"] if case["name"] == "cx_modules")
    actions = suite["actions"]
    compile_action = next(row for row in actions if "--module-ordinary" in row["argv"])
    argv = compile_action["argv"]
    tamper(check, compile_action, "exitCode", 1)
    tamper(check, compile_action, "argv", [*argv, "-std=c++20"])
    tamper(check, compile_action, "argv", [*argv, "--target=windows"])
    tamper(check, compile_action, "argv", [*argv, "--sysroot=/wrong"])
    tamper(check, argv, argv.index("-c") + 1, str(Path(report["cxRoot"]) / "other.cppm"))
    tamper(check, suite, "actions", [action for action in actions if action is not compile_action])
    tamper(check, suite, "actions", [*actions, compile_action])
    tamper(check, suite, "compiled", [*suite["compiled"], suite["compiled"][0]])
    print("N2 module action refusals", 8)


def check_records(receipt):
    for key in ("generation1", "generation2"):
        generation = receipt[key]
        install, manifest, observations = material(generation)
        check_archive(Path(install["archive"]))
        check = lambda: installed(generation, install, manifest)
        check()
        tamper(check, install, "installedBytes", install["installedBytes"] + 1)
        tamper(check, install, "headerFiles", install["headerFiles"] + 1)
        tamper(check, install, "runtimeObjectBytes", install["runtimeObjectBytes"] + 1)
        tamper(check, install, "archiveMembers", install["archiveMembers"] + 1)
        tamper(check, manifest["files"]["bin/cxc"], "kind", "native-header")
        tamper(check, manifest, "files", {k: v for k, v in manifest["files"].items() if k != "bin/cxc"})
        check = lambda: scalar_observations(generation, observations)
        check()
        incomplete = {k: v for k, v in observations.items() if k != "directive"}
        rejected(lambda: scalar_observations(generation, incomplete))
        tamper(check, observations["execute"], "rc", 0)
        tamper(check, observations["directive"], "message", "wrong diagnostic")
        tamper(check, observations["compile"]["summary"], "validatedABI", False)
        tamper(check, observations["compile"]["dependencies"]["inputs"][0], "sha256", "0" * 64)
        tamper(check, observations["link"]["proof"], "sdkSysroot", receipt["seedSysroot"])
    print("SDK and recorded scalar refusals", 28)


def main():
    p = parser(partial=True)
    p.description = __doc__
    args = p.parse_args()
    path = regular(args.cxc_receipt.absolute(), "CXC receipt")
    cxc = read_json(path)
    compiler_profile(cxc)
    check = lambda: compiler_profile(cxc)
    tamper(check, cxc, "status", "blocked")
    tamper(check, cxc, "stage", "S40strict")
    tamper(check, cxc, "sdkComponent", "freestanding-errno")
    tamper(check, cxc["generation2"], "producer", cxc["seedCompiler"])
    tamper(check, cxc["generation2"], "installedDriver", cxc["generation1"]["installedDriver"])
    rejected(lambda: evidence({"n2": path, "test": path}))
    with TemporaryDirectory() as tmp:
        file = Path(tmp) / "joint.json"
        publish(file, {"accepted": False})
        rejected(lambda: publish(file, {}))
        require(read_json(file) == {"accepted": False}, "overwrote existing evidence")
    print("N2 identity and publication refusals", 7)
    check_records(cxc)
    if args.cxc_products:
        product = read_json(regular(args.cxc_products.absolute(), "N2 products"))
        check_module_actions(product)
    if not (args.cx_receipt or args.cx_products or args.self_use):
        require(observe_cxc(cxc)["accepted"], "incomplete physical CXC generation")
        print("compiler material", verify_material(cxc))
        if args.cxc_products:
            check = lambda: compiler_product_check(args.cxc_root, product, path)
            check()
            tamper(check, product, "tests", product["tests"][:-1])
            tamper(check, product, "driver", cxc["seedCompiler"])
            print("N2 product refusals", 2)
        return
    require(all(getattr(args, key) for key in ROLES), "full test requires all five receipts")
    require(verify(args)["accepted"], "no accepted joint result")
    paths, identities, docs = load(args)
    check = lambda: bind(paths, identities, docs)
    check()
    cold, own, compiler, projects = [docs[key] for key in ROLES[1:]]
    tamper(check, cold, "seedCompiler", cxc["generation1"]["installedDriver"])
    tamper(check, cold, "stage", "S40strict")
    tamper(check, cold, "fullProductAccepted", False)
    tamper(check, cold["nativeClosure"]["link"], "output", cold["seedCx"])
    tamper(check, own, "status", "blocked")
    tamper(check, own, "fullRegeneration", True)
    tamper(check, own, "cxSha256", "0" * 64)
    tamper(check, own, "cxcReceipt", str(paths["cx_receipt"]))
    tamper(check, compiler, "driver", cxc["seedCompiler"])
    tamper(check, compiler, "tests", [])
    tamper(check, projects, "x1", cold["seedCx"])
    tamper(check, projects, "cxReceipt", str(path))
    tamper(check, projects, "accepted", False)
    tamper(lambda: cross_project_inputs(compiler, cold), compiler, "cxRoot", str(path.parent))
    print("joint cross-record refusals", 14)


if __name__ == "__main__":
    main()
