#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Build one offline header inventory against both the frozen S40 limits and the preceding release."""

import argparse
import json
from pathlib import Path, PurePosixPath
import tempfile

if __package__:
    from . import s40header_budget as budget, s40header_entry as entry
else:
    import s40header_budget as budget
    import s40header_entry as entry

h = entry.h
BLOOD = "3eb2155a3813b300d9bb39310cc464eb518cf2b00aefa19a87b6269fc49eaa53"


def check_manifest(receipt, names):
    inventory = receipt["sourceInventory"]
    ids = ["entry/cxc", "entry/cxc_native", *names]
    h.require(
        names
        and ids == [s["id"] for s in inventory]
        and len(ids) == len(set(ids)) == receipt["sourceCount"]
        and sum(s["sourceBytes"] for s in inventory) == receipt["sourceBytes"],
        "Make inventory mismatch",
    )
    for row, relative in zip(
        inventory, ["dev/cxc.cpp", "dev/cppgm.cpp", *("dev/src/" + v + ".cpp" for v in names)]
    ):
        h.require(
            row["relative"] == relative
            and row["source"] == receipt["sourceRoot"] + "/" + relative
            and not {"", ".", ".."}.intersection(relative.split("/")),
            "unbound source path",
        )
    for key in ("generation1", "generation2"):
        gen = receipt[key]
        h.require(gen["accepted"] == gen["attempted"] == len(ids) and gen["notAttempted"] == 0, f"incomplete {key}")
        actions = h.jobs(inventory, gen["actions"], len(ids))
        for row in inventory:
            a = actions[row["id"]]
            h.require(
                a["accepted"] is True
                and a["rc"] == 0
                and a["timedOut"] is False
                and a["argv"][0] == gen["producer"]
                and a["sourceSha256"] == row["sha256"],
                f"unbound {key} action {row['id']}",
            )


class Candidate(entry.Blood):
    """Read only the pinned receipt, graph and their inputs. Do not infer actions from directory listings."""

    def __init__(self, args):
        self.n = n = entry.document(args.receipt, args.receipt_sha256)
        self.root = args.receipt.resolve().parents[1]
        self.prefix = n["sourceRoot"].rsplit("/", 1)[0] + "/"
        self.source = self.path(n["sourceRoot"])
        g1, g2 = n["generation1"], n["generation2"]
        h.require(
            n["schema"] == "cxc.native-self-bootstrap.v2"
            and n["status"] == "accepted"
            and n["safety"] == "ordinary-native"
            and n["stage"] == "S40"
            and n["blockedAt"] is None
            and n["sdkComponent"] == "freestanding-runtime"
            and g1["producer"] == n["seedCompiler"]
            and g1["installedDriver"] == g2["producer"]
            and g1["binarySha256"] == g2["producerSha256"] == g2["binarySha256"] == args.compiler_sha256,
            "wrong N1/N2 receipt or driver",
        )
        for key in ("generation1", "generation2"):
            gen = n[key]
            driver = self.path(gen["installedDriver"])
            h.require(
                driver == args.receipt.resolve().parent / key / "sdk/bin/cxc"
                and gen["stage"] == n["stage"]
                and gen["link"]["proof"]["linker"] == "cxclinker"
                and all(gen[x]["accepted"] is True for x in ("install", "test", "link", "productTests")),
                "unbound compiler product",
            )
            h.read(driver, args.compiler_sha256)
            h.read(self.path(gen["binary"]), args.compiler_sha256)
        self.g = g = entry.document(args.graph, args.graph_sha256)
        h.require(
            g["schema"] == "cx.s40blood-graph.v1"
            and g["reusable"] is False
            and g["compilerSha256"] == args.compiler_sha256
            and g["imageSha256"] == args.image_sha256,
            "unexpected CX graph receipt",
        )
        self.ws = args.stage.resolve(strict=True)
        self.src = args.source.resolve(strict=True)
        self.external = args.external.resolve(strict=True)
        hashes = g["reportSha256"]
        self.x = x = entry.document(args.cold, hashes["cold"])
        hot = entry.document(args.hot, hashes["hot"])
        (cache,) = entry.local(self.ws, "ws/.cx/native-incremental").glob("*.json")
        self.cache = entry.document(cache, hashes["receipt"])
        self.cxroot = x["outputs"]["cx"].split("/.cx/native-dag/")[0]
        self.ext = str(
            PurePosixPath(self.cache["actions"]["link"]["action"]["runtimeDirectory"]).parent / "include"
        )
        h.require(
            x["compiler"]["driverSha256"] == self.cache["context"]["driverDigest"] == args.compiler_sha256
            and x["compiler"]["nativeSdk"]["driver"] == g2["installedDriver"]
            and x["status"] == "linked"
            and x["compiled"] == g["translationUnits"] > 0
            and x["cached"] == 0
            and x["nativePackageMode"] == "ordinary-native"
            and x["bootstrapStage"] == "S40"
            and hot["cached"] == x["compiled"]
            and hot["compiled"] == 0
            and hot["status"] == "reused"
            and hot["outputs"] == x["outputs"]
            and len(hot["units"]) == len(x["units"])
            and all(
                b == dict(a, state="reused", microseconds=b["microseconds"])
                for a, b in zip(x["units"], hot["units"])
            ),
            "unbound CX cold/hot builds",
        )
        h.read(self.cx_path(x["outputs"]["cx"]), args.image_sha256)
        self.anchors = dict(
            s40Joint=h.JOINT,
            s40Inventory=entry.S40,
            bloodN2Receipt=args.receipt_sha256,
            bloodGraph=args.graph_sha256,
            compiler=args.compiler_sha256,
            cx=args.image_sha256,
            reports=hashes,
        )

    def n2_rows(self):
        query = self.n["manifestQuery"]
        h.require(
            query["accepted"] is True
            and query["rc"] == 0
            and query["timedOut"] is False
            and query["cwd"] == self.n["sourceRoot"] + "/dev"
            and query["argv"][-1] == "s40-native-sources",
            "incomplete Make query",
        )
        check_manifest(self.n, h.read(self.path(query["stdout"])).decode("ascii").splitlines())
        generation = self.n["generation2"]
        for action in generation["actions"]:
            yield action, self.dependencies(action, generation["producer"])

    def cx_rows(self):
        h.require(
            {k for k in self.cache["actions"] if k.startswith("tu/")} == {a["unit"] for a in self.g["units"]},
            "CX cache action inventory differs from graph",
        )
        for a, dep in super().cx_rows():
            args = a["argv"]
            h.require(
                a["mode"] == "ordinary-native"
                and args[args.index("-c") + 1] == a["source"]
                and {
                    "-std=c++29",
                    "--target=linux",
                    "--compile-device=cpu",
                    "--backend=native",
                    "-ffreestanding",
                    "--sdk-component=freestanding-runtime",
                }
                <= set(args),
                "unbound CX compilation",
            )
            yield a, dep


def collect(args, out):
    baseline, prior = budget.certificates(args.baseline, args.prior, args.prior_sha256)
    if args.raw:
        h.require(entry.baseline(args.raw.resolve(strict=True), args.baseline) == baseline, "wrong S40 capture")
    arc = Candidate(args)
    current = entry.inventory(arc, out / "entry")
    h.require(
        current["graphs"]["CX-X1"]["allInputs"]["logicalBytes"] == arc.g["logicalInputBytes"]
        and current["graphs"]["CX-X1"]["distinctSources"] == arc.g["sources"]
        and not current["externalRecordOnly"],
        "incomplete CX backing",
    )
    now = entry.snapshot(out / "entry", current)

    def compare(directory, stats, output):
        return entry.compare(entry.snapshot(directory, stats), now, stats, current, output, membership=True)

    (out / "previous").mkdir()
    result = dict(
        schema="cx.s40header-entry.v1",
        scope="offline-production-inputs",
        reusable=False,
        anchors=arc.anchors,
        s40=baseline,
        entry=current,
        comparison=compare(args.baseline, baseline, out),
        prior=dict(
            inventorySha256=args.prior_sha256,
            anchors=prior["anchors"],
            comparison=compare(args.prior / "entry", prior["entry"], out / "previous"),
        ),
    )
    (out / "summary.json").write_text(
        json.dumps(result, indent=2, sort_keys=True, ensure_ascii=False) + "\n", encoding="utf-8"
    )
    return result


def main():
    p = argparse.ArgumentParser(description=__doc__)
    keys = ("baseline", "prior", "receipt", "graph", "stage", "cold", "hot", "source", "external")
    for key in (*keys, "output"):
        p.add_argument("--" + key, type=Path, required=True)
    for key in ("receipt", "compiler", "graph", "image"):
        p.add_argument("--" + key + "-sha256", required=True)
    p.add_argument("--prior-sha256", default=BLOOD)
    p.add_argument("--raw", type=Path, help="optionally rebind the published S40 joint archive")
    args = p.parse_args()
    output = args.output
    try:
        paths = [getattr(args, key).resolve(strict=True) for key in keys]
        paths.append(args.receipt.resolve(strict=True).parents[1])
        if args.raw:
            paths.append(args.raw.resolve(strict=True))
        h.require(
            all(budget.HEX.fullmatch(v) for k, v in vars(args).items() if k.endswith("_sha256")),
            "expected independent SHA-256 anchors",
        )
        h.require(
            not output.exists()
            and not output.is_symlink()
            and not any(output.resolve().is_relative_to(path) for path in paths),
            "choose a fresh output outside the archives",
        )
        output.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=output.parent) as tmp:
            folder = Path(tmp) / "data"
            folder.mkdir()
            result = collect(args, folder)
            folder.rename(output)
    except (AttributeError, KeyError, TypeError, IndexError, ValueError, OSError) as exc:
        p.error(str(exc))
    print("entry sha256", h.digest(h.read(output / "summary.json")))
    for graph, row in result["comparison"]["graphs"].items():
        print(graph, row["actionChanges"], row["headers"])


if __name__ == "__main__":
    main()
