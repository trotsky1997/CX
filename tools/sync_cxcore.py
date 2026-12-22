#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Synchronize and verify multi-version cxcore packages against support/cx headers.

Multi-version source ownership:
  - Published releases, including the current sealed version (IMMUTABLE, READ-ONLY):
      * cxcore@0.1.0 -> cx-index/sources/cxcore (source.project = "cxcore", source.path = ".")
        Frozen 7-file release (sourceSha256 = 677e8b4140c143e7ce2d180bcf6e91ea0a896d7d8a2dce9f55c41b9d8d65d63f).
        Neither its package files nor its index release record may ever be modified or
        refreshed by --write. Any drift or tampering fails BEFORE ANY write.
  - Active release (synchronized only while absent from PUBLISHED_RELEASES):
      * cxcore@0.8.0 -> cx-index/sources/cxcore-0-8-0 (source.project = "cxcore-0-8-0", source.path = ".")
        Versions 0.1.0 through 0.8.0 are sealed; --write is a read-only no-op until the next active version.
        Authoritative header ownership:
          - support/cx/safety.hpp         -> src/cx/safety.hpp
          - support/cx/core.hpp           -> src/cx/core.hpp
          - support/cx/core/result.hpp    -> src/cx/core/result.hpp
          - support/cx/core/bounded.hpp   -> src/cx/core/bounded.hpp
          - support/cx/core/text.hpp      -> src/cx/core/text.hpp
          - support/cx/core/buffer.hpp    -> src/cx/core/buffer.hpp
          - support/cx/core/owned_text.hpp -> src/cx/core/owned_text.hpp
          - support/cx/core/path.hpp -> src/cx/core/path.hpp
          - support/cx/core/stream.hpp -> src/cx/core/stream.hpp
          - support/cx/core/memory_stream.hpp -> src/cx/core/memory_stream.hpp
          - support/cx/core/transfer.hpp -> src/cx/core/transfer.hpp
          - support/cx/core/read.hpp -> src/cx/core/read.hpp
          - support/cx/core/write.hpp -> src/cx/core/write.hpp
          - support/cx/core/static_vec.hpp -> src/cx/core/static_vec.hpp
          - support/cx/core/ring.hpp -> src/cx/core/ring.hpp
        Package-owned files inside cx-index/sources/cxcore-0-8-0/:
          - cx.toml
          - LICENSE (Apache-2.0 attribution matching cx-index/sources/cx-model/LICENSE)
          - src/cx.core.cppm

Validated cx.toml <-> cx-index/index.json metadata contract (checked across ALL releases):
  - [package].name == "cxcore"
  - [package].version (x.y.z semver) matches its release record; no duplicate/untracked versions
  - [package].cpp (in {23, 26, 29}) == release cpp
  - [package].exports == ["cx.core"] == release exports
  - [package].license == "Apache-2.0"
  - [package].consumer-cpp (if present): distinct modes >= cpp, containing cpp, subset of {23, 26, 29}
  - [safety].mode == "strict"
  - No dependencies / build-dependencies / dev-dependencies / native / generate sections
  - index packages.cxcore.owner == "cx"
  - index release dependencies == {}
  - index release source.project matches ^[a-z][a-zA-Z0-9_-]{0,62}$ and unique package root
  - index release source.path is safe relative path (currently ".")
  - index release metadataTarget is a non-empty string, preserved untouched by --write
  - Unrelated packages, bindings, and historical cxcore release records are never modified by --write

Defensive write preflight assumptions:
  - Default check mode is strictly read-only.
  - Before the first mkdir, copy, or file write in --write mode, EVERY historical published release
    (files, manifests, exact per-file SHA-256 inventory, and index records) AND EVERY active input,
    package directory, destination parent directory chain up to the canonical checkout root, and
    destination file is preflighted to reject symlinks, Windows junctions/reparse points,
    non-directory parents, non-regular existing targets, stray files, and canonical escapes outside
    the root, and all TOML/index metadata contracts are validated.
  - Failed preflight or historical drift aborts BEFORE ANY filesystem mutation, preserving all
    source and index bytes.
  - This preflight checks static tree integrity prior to writing; it does not claim OS-level
    atomic immunity against arbitrary concurrent directory replacement (TOCTOU) by another process.
"""
from __future__ import annotations

import argparse
from dataclasses import dataclass
from hashlib import sha256
import json
import os
from pathlib import Path
import re
import stat
import sys
import tomllib

ROOT = Path(__file__).resolve().parents[1]


@dataclass(frozen=True)
class PublishedReleaseSpec:
    version: str
    source_project: str
    source_path: str
    cpp: int
    exports: tuple[str, ...]
    source_sha256: str
    metadata_target: str
    expected_files: dict[str, str]

    @property
    def package_rel(self) -> str:
        if self.source_path == ".":
            return f"cx-index/sources/{self.source_project}"
        return f"cx-index/sources/{self.source_project}/{self.source_path}"


@dataclass(frozen=True)
class ActiveReleaseSpec:
    version: str
    source_project: str
    source_path: str
    synced_headers: tuple[tuple[str, str], ...]

    @property
    def package_rel(self) -> str:
        if self.source_path == ".":
            return f"cx-index/sources/{self.source_project}"
        return f"cx-index/sources/{self.source_project}/{self.source_path}"

    @property
    def expected_src_files(self) -> frozenset[str]:
        return frozenset({"src/cx.core.cppm", *(dst for _, dst in self.synced_headers)})


# Immutable release seals, including the current version once prepared for publication.
# These pins are never refreshed by --write; changing material requires a new version.
PUBLISHED_RELEASES: dict[str, PublishedReleaseSpec] = {
    "0.1.0": PublishedReleaseSpec(
        version="0.1.0",
        source_project="cxcore",
        source_path=".",
        cpp=23,
        exports=("cx.core",),
        source_sha256="677e8b4140c143e7ce2d180bcf6e91ea0a896d7d8a2dce9f55c41b9d8d65d63f",
        metadata_target="windows-x64-gnu",
        expected_files={
            "LICENSE": "cfc7749b96f63bd31c3c42b5c471bf756814053e847c10f3eb003417bc523d30",
            "cx.toml": "b9d673cabb1d00231dce8ebd7ee7b739c9003e76a696fbcda5c966e8622d67e2",
            "src/cx.core.cppm": "5c1376da52726e83d9718aa7c2105b494f540a67e9ce4a15becc3e20b9587b54",
            "src/cx/core.hpp": "b9c0a0c45027b2c40d97560d15aace02ab3415e1b1ea3c417129338581496509",
            "src/cx/safety.hpp": "f5f1b680c5f800dfc9a42b038a2c48e5a07911a6f5c5dd95f8dff08328c597e6",
            "src/cx/core/bounded.hpp": "369943dd92fe002afe8b886f6f9844c6fb604ca7fd7ed8ff2717a47423c9abfb",
            "src/cx/core/result.hpp": "13cf902bffa6275debd105b87f019e5517dc563e58533184225435611b4d14d2",
        },
    ),
    "0.2.0": PublishedReleaseSpec(
        version="0.2.0",
        source_project="cxcore-0-2-0",
        source_path=".",
        cpp=23,
        exports=("cx.core",),
        source_sha256="9a5e1f68ff98a10afcef8a2b8697e06e0073a267d7f2d045957096338cccf4f7",
        metadata_target="windows-x64-gnu",
        expected_files={
            "LICENSE": "cfc7749b96f63bd31c3c42b5c471bf756814053e847c10f3eb003417bc523d30",
            "cx.toml": "2b5f1087fcbe195c80c43f289c8fe5eaca738f57922d934c166d78fe058d5116",
            "src/cx.core.cppm": "c78c6cf17dba42257b2b6cd24c8559cea6e4ca313d53fb2b11f4736f5134220c",
            "src/cx/core.hpp": "01cdf739d1ac9c81ab675db1c61dc9ba02b7c5007fc5e3a65cb025b9d8b868fc",
            "src/cx/safety.hpp": "f5f1b680c5f800dfc9a42b038a2c48e5a07911a6f5c5dd95f8dff08328c597e6",
            "src/cx/core/bounded.hpp": "369943dd92fe002afe8b886f6f9844c6fb604ca7fd7ed8ff2717a47423c9abfb",
            "src/cx/core/result.hpp": "642a09a81cdc53ad5b041494c9d33f9af1b9448109f2d290c8767663d6cd4177",
            "src/cx/core/text.hpp": "d2a2e1555bc58fa420e04a7f2b5fd9a0773a2d50fcaa6588140c6261b24f8a90",
        },
    ),
    "0.3.0": PublishedReleaseSpec(
        version="0.3.0",
        source_project="cxcore-0-3-0",
        source_path=".",
        cpp=23,
        exports=("cx.core",),
        source_sha256="1b337dbaebb8bf05474a1b91655ddc0942aeace5b0f51c30e2755969b022d09f",
        metadata_target="windows-x64-gnu",
        expected_files={
            "LICENSE": "cfc7749b96f63bd31c3c42b5c471bf756814053e847c10f3eb003417bc523d30",
            "cx.toml": "6b4f7ecfbc5bc252955e8a1da1dc1082bc1c5b996b1371b343025268a59365b1",
            "src/cx.core.cppm": "07221da66f3ce80cdec5f986ac378d17f8692772162e44ade76da48afdc06134",
            "src/cx/core.hpp": "5312d68b38e42edb3130690624da6825def914cdb664cdee351ae4716b2b9f90",
            "src/cx/safety.hpp": "f5f1b680c5f800dfc9a42b038a2c48e5a07911a6f5c5dd95f8dff08328c597e6",
            "src/cx/core/bounded.hpp": "369943dd92fe002afe8b886f6f9844c6fb604ca7fd7ed8ff2717a47423c9abfb",
            "src/cx/core/buffer.hpp": "9a840d3c975c5ef5a9b3d06609b121792aee0b5424bec568b04a4b582ffcc91b",
            "src/cx/core/owned_text.hpp": "949a2119dd96a445e6654821ada538414a4244dd23e65436957a120e7ce02ba4",
            "src/cx/core/result.hpp": "642a09a81cdc53ad5b041494c9d33f9af1b9448109f2d290c8767663d6cd4177",
            "src/cx/core/text.hpp": "d2a2e1555bc58fa420e04a7f2b5fd9a0773a2d50fcaa6588140c6261b24f8a90"
},
    ),
    "0.4.0": PublishedReleaseSpec(
        version="0.4.0",
        source_project="cxcore-0-4-0",
        source_path=".",
        cpp=23,
        exports=("cx.core",),
        source_sha256="4d2d8131c4003c0c428044430584ae7099d83db924e6d1c567fa0dd6912c3c6a",
        metadata_target="linux-x64",
        expected_files={
            "LICENSE": "cfc7749b96f63bd31c3c42b5c471bf756814053e847c10f3eb003417bc523d30",
            "cx.toml": "38702e8542a3e555dea5442f48f17a63b694aa128b4a40d3bf20a27ab4d26b35",
            "src/cx.core.cppm": "a5aefceea89903e07c84ebcbb30aa45cd754aa1816086cacd17ab4a33f5e5884",
            "src/cx/core.hpp": "14e4a67bd246a64d2918d23c648a450480791aa093e091c483be095d0b2a38d2",
            "src/cx/safety.hpp": "f5f1b680c5f800dfc9a42b038a2c48e5a07911a6f5c5dd95f8dff08328c597e6",
            "src/cx/core/bounded.hpp": "369943dd92fe002afe8b886f6f9844c6fb604ca7fd7ed8ff2717a47423c9abfb",
            "src/cx/core/buffer.hpp": "9a840d3c975c5ef5a9b3d06609b121792aee0b5424bec568b04a4b582ffcc91b",
            "src/cx/core/memory_stream.hpp": "504d2394124fb139d83447fd8e12465a543f5b0d3c64bc563b89eb3b6a1742ae",
            "src/cx/core/owned_text.hpp": "949a2119dd96a445e6654821ada538414a4244dd23e65436957a120e7ce02ba4",
            "src/cx/core/path.hpp": "051410ca473f80d4707df080305eb63c33e4ca5adbd47b94576847350a82867e",
            "src/cx/core/result.hpp": "642a09a81cdc53ad5b041494c9d33f9af1b9448109f2d290c8767663d6cd4177",
            "src/cx/core/stream.hpp": "96893b119358156b6cc0645b42abfe01b0fec03d6cde8fc6fe2f38011b0ca990",
            "src/cx/core/text.hpp": "d2a2e1555bc58fa420e04a7f2b5fd9a0773a2d50fcaa6588140c6261b24f8a90",
            "src/cx/core/transfer.hpp": "836328aeec2ba48ba3968c653b62d48621e7c4363c9bd035e4c329440a3da449",
        },
    ),
    "0.5.0": PublishedReleaseSpec(
        version="0.5.0",
        source_project="cxcore-0-5-0",
        source_path=".",
        cpp=23,
        exports=("cx.core",),
        source_sha256="9f8af4af334dd197a3f393ece1f7c4e1361d493289ca07cf7d64a716a6429644",
        metadata_target="linux-x64",
        expected_files={
            "LICENSE": "cfc7749b96f63bd31c3c42b5c471bf756814053e847c10f3eb003417bc523d30",
            "cx.toml": "73b3ba7e697fef7bbaf262431b501ad2889a0343e3a43c25f40b07d3f699507c",
            "src/cx.core.cppm": "da2081616d20340da64d257d1b97a8c0dd5eadfb9691b4ba5a8995aa9be05c06",
            "src/cx/core.hpp": "804aa521f5a8f8711282f958f953d7fc5f72f2cfe4aa78c2405d8e4ea2964292",
            "src/cx/safety.hpp": "f5f1b680c5f800dfc9a42b038a2c48e5a07911a6f5c5dd95f8dff08328c597e6",
            "src/cx/core/bounded.hpp": "369943dd92fe002afe8b886f6f9844c6fb604ca7fd7ed8ff2717a47423c9abfb",
            "src/cx/core/buffer.hpp": "9a840d3c975c5ef5a9b3d06609b121792aee0b5424bec568b04a4b582ffcc91b",
            "src/cx/core/memory_stream.hpp": "504d2394124fb139d83447fd8e12465a543f5b0d3c64bc563b89eb3b6a1742ae",
            "src/cx/core/owned_text.hpp": "949a2119dd96a445e6654821ada538414a4244dd23e65436957a120e7ce02ba4",
            "src/cx/core/path.hpp": "051410ca473f80d4707df080305eb63c33e4ca5adbd47b94576847350a82867e",
            "src/cx/core/result.hpp": "642a09a81cdc53ad5b041494c9d33f9af1b9448109f2d290c8767663d6cd4177",
            "src/cx/core/ring.hpp": "1859d4e11fdd1d4ba2b6c31ec7b7cff65f8075386d980d48c959846e44728b50",
            "src/cx/core/static_vec.hpp": "0732768013a1b6cd3fce7f3fc379f4ec5e16642fe6cdaec8ba03fea9016a37b4",
            "src/cx/core/stream.hpp": "96893b119358156b6cc0645b42abfe01b0fec03d6cde8fc6fe2f38011b0ca990",
            "src/cx/core/text.hpp": "d2a2e1555bc58fa420e04a7f2b5fd9a0773a2d50fcaa6588140c6261b24f8a90",
            "src/cx/core/transfer.hpp": "836328aeec2ba48ba3968c653b62d48621e7c4363c9bd035e4c329440a3da449",
        },
    ),
    "0.6.0": PublishedReleaseSpec(
        version="0.6.0",
        source_project="cxcore-0-6-0",
        source_path=".",
        cpp=23,
        exports=("cx.core",),
        source_sha256="f56b8ec5c74c3a79538ea686b1d65841d8145afd5c2d70828db7bd7370423fb2",
        metadata_target="linux-x64",
        expected_files={
            "LICENSE": "cfc7749b96f63bd31c3c42b5c471bf756814053e847c10f3eb003417bc523d30",
            "cx.toml": "5e86de5feba8c2012974dea31a9df26e82a1a2c6aacb0477db9c3c58a63cac01",
            "src/cx.core.cppm": "da2081616d20340da64d257d1b97a8c0dd5eadfb9691b4ba5a8995aa9be05c06",
            "src/cx/core.hpp": "804aa521f5a8f8711282f958f953d7fc5f72f2cfe4aa78c2405d8e4ea2964292",
            "src/cx/safety.hpp": "f5f1b680c5f800dfc9a42b038a2c48e5a07911a6f5c5dd95f8dff08328c597e6",
            "src/cx/core/bounded.hpp": "369943dd92fe002afe8b886f6f9844c6fb604ca7fd7ed8ff2717a47423c9abfb",
            "src/cx/core/buffer.hpp": "9a840d3c975c5ef5a9b3d06609b121792aee0b5424bec568b04a4b582ffcc91b",
            "src/cx/core/memory_stream.hpp": "504d2394124fb139d83447fd8e12465a543f5b0d3c64bc563b89eb3b6a1742ae",
            "src/cx/core/owned_text.hpp": "807f7d52fa7883104955f3e901e834b2a06cae923505437a09013992da747ea4",
            "src/cx/core/path.hpp": "2f820b6826e7563b2fb7df6ad3ed26684d2b099041b2b4437326a1893bb608de",
            "src/cx/core/result.hpp": "642a09a81cdc53ad5b041494c9d33f9af1b9448109f2d290c8767663d6cd4177",
            "src/cx/core/ring.hpp": "1859d4e11fdd1d4ba2b6c31ec7b7cff65f8075386d980d48c959846e44728b50",
            "src/cx/core/static_vec.hpp": "0732768013a1b6cd3fce7f3fc379f4ec5e16642fe6cdaec8ba03fea9016a37b4",
            "src/cx/core/stream.hpp": "96893b119358156b6cc0645b42abfe01b0fec03d6cde8fc6fe2f38011b0ca990",
            "src/cx/core/text.hpp": "c67b7a723b3d1cbf2e6e5b6577b26b5df44af671e557dcbb3a859a0262b14db9",
            "src/cx/core/transfer.hpp": "836328aeec2ba48ba3968c653b62d48621e7c4363c9bd035e4c329440a3da449",
        },
    ),
    "0.7.0": PublishedReleaseSpec(
        version="0.7.0",
        source_project="cxcore-0-7-0",
        source_path=".",
        cpp=23,
        exports=("cx.core",),
        source_sha256="d31f01d676f714fb2c30c0f324a44cf3a5960f712b64975a0ded080f15649626",
        metadata_target="linux-x64",
        expected_files={
            "cx.toml": "d2e5d1a1bafe07c6e80d40ee42e7bdc125a13147f356798aeb6c3ef79bddc25a",
            "LICENSE": "cfc7749b96f63bd31c3c42b5c471bf756814053e847c10f3eb003417bc523d30",
            "src/cx/core/bounded.hpp": "369943dd92fe002afe8b886f6f9844c6fb604ca7fd7ed8ff2717a47423c9abfb",
            "src/cx/core/buffer.hpp": "9a840d3c975c5ef5a9b3d06609b121792aee0b5424bec568b04a4b582ffcc91b",
            "src/cx/core/memory_stream.hpp": "504d2394124fb139d83447fd8e12465a543f5b0d3c64bc563b89eb3b6a1742ae",
            "src/cx/core/owned_text.hpp": "807f7d52fa7883104955f3e901e834b2a06cae923505437a09013992da747ea4",
            "src/cx/core/path.hpp": "2f820b6826e7563b2fb7df6ad3ed26684d2b099041b2b4437326a1893bb608de",
            "src/cx/core/read.hpp": "c7dda901ecb716a55b0e0a5e094816736cb6e88102093c0063ca77175de8d9a2",
            "src/cx/core/result.hpp": "642a09a81cdc53ad5b041494c9d33f9af1b9448109f2d290c8767663d6cd4177",
            "src/cx/core/ring.hpp": "1859d4e11fdd1d4ba2b6c31ec7b7cff65f8075386d980d48c959846e44728b50",
            "src/cx/core/static_vec.hpp": "0732768013a1b6cd3fce7f3fc379f4ec5e16642fe6cdaec8ba03fea9016a37b4",
            "src/cx/core/stream.hpp": "96893b119358156b6cc0645b42abfe01b0fec03d6cde8fc6fe2f38011b0ca990",
            "src/cx/core/text.hpp": "c67b7a723b3d1cbf2e6e5b6577b26b5df44af671e557dcbb3a859a0262b14db9",
            "src/cx/core/transfer.hpp": "836328aeec2ba48ba3968c653b62d48621e7c4363c9bd035e4c329440a3da449",
            "src/cx/core.hpp": "10b8b3ff6641ceaa036ef15c1541dfcc5fe8629c02e6200c52afce3e16398015",
            "src/cx/safety.hpp": "f5f1b680c5f800dfc9a42b038a2c48e5a07911a6f5c5dd95f8dff08328c597e6",
            "src/cx.core.cppm": "5bd5b847fb3cdf65e2a013a0104a66ed0dc4380fa0c1d42225be47f0b5950d59",
        },
    ),
    "0.8.0": PublishedReleaseSpec(
        version="0.8.0",
        source_project="cxcore-0-8-0",
        source_path=".",
        cpp=23,
        exports=("cx.core",),
        source_sha256="78b7ce201a56cf199a029aa12b339a9c296723c8408b77b172c1514f693acdaf",
        metadata_target="linux-x64",
        expected_files={
            "LICENSE": "cfc7749b96f63bd31c3c42b5c471bf756814053e847c10f3eb003417bc523d30",
            "cx.toml": "d756e33deec2c989eeb89ffff651ceb87fd28bf9475b06d9dbe457153d63cc1d",
            "src/cx.core.cppm": "d1121c903d36cca65461ef8bc9206e1670aef15e61da5810098fdbf929837306",
            "src/cx/core.hpp": "fe836f427da0f114117c25ce2b5467ff8b29e0c1149225f18142cdf70a0a057c",
            "src/cx/core/bounded.hpp": "369943dd92fe002afe8b886f6f9844c6fb604ca7fd7ed8ff2717a47423c9abfb",
            "src/cx/core/buffer.hpp": "9a840d3c975c5ef5a9b3d06609b121792aee0b5424bec568b04a4b582ffcc91b",
            "src/cx/core/memory_stream.hpp": "504d2394124fb139d83447fd8e12465a543f5b0d3c64bc563b89eb3b6a1742ae",
            "src/cx/core/owned_text.hpp": "807f7d52fa7883104955f3e901e834b2a06cae923505437a09013992da747ea4",
            "src/cx/core/path.hpp": "2f820b6826e7563b2fb7df6ad3ed26684d2b099041b2b4437326a1893bb608de",
            "src/cx/core/read.hpp": "c7dda901ecb716a55b0e0a5e094816736cb6e88102093c0063ca77175de8d9a2",
            "src/cx/core/result.hpp": "642a09a81cdc53ad5b041494c9d33f9af1b9448109f2d290c8767663d6cd4177",
            "src/cx/core/ring.hpp": "1859d4e11fdd1d4ba2b6c31ec7b7cff65f8075386d980d48c959846e44728b50",
            "src/cx/core/static_vec.hpp": "0732768013a1b6cd3fce7f3fc379f4ec5e16642fe6cdaec8ba03fea9016a37b4",
            "src/cx/core/stream.hpp": "96893b119358156b6cc0645b42abfe01b0fec03d6cde8fc6fe2f38011b0ca990",
            "src/cx/core/text.hpp": "c67b7a723b3d1cbf2e6e5b6577b26b5df44af671e557dcbb3a859a0262b14db9",
            "src/cx/core/transfer.hpp": "836328aeec2ba48ba3968c653b62d48621e7c4363c9bd035e4c329440a3da449",
            "src/cx/core/write.hpp": "f86ca7bd54dfa162d6f14fbadc9498c7befb8746eb1e03c8734e9c4f046b1c9b",
            "src/cx/safety.hpp": "f5f1b680c5f800dfc9a42b038a2c48e5a07911a6f5c5dd95f8dff08328c597e6",
        },
    ),
}

# Active release receiving canonical support/cx headers.
ACTIVE_RELEASE = ActiveReleaseSpec(
    version="0.8.0",
    source_project="cxcore-0-8-0",
    source_path=".",
    synced_headers=(
        ("support/cx/safety.hpp", "src/cx/safety.hpp"),
        ("support/cx/core.hpp", "src/cx/core.hpp"),
        ("support/cx/core/result.hpp", "src/cx/core/result.hpp"),
        ("support/cx/core/bounded.hpp", "src/cx/core/bounded.hpp"),
        ("support/cx/core/text.hpp", "src/cx/core/text.hpp"),
        ("support/cx/core/buffer.hpp", "src/cx/core/buffer.hpp"),
        ("support/cx/core/owned_text.hpp", "src/cx/core/owned_text.hpp"),
        ("support/cx/core/path.hpp", "src/cx/core/path.hpp"),
        ("support/cx/core/stream.hpp", "src/cx/core/stream.hpp"),
        ("support/cx/core/memory_stream.hpp", "src/cx/core/memory_stream.hpp"),
        ("support/cx/core/transfer.hpp", "src/cx/core/transfer.hpp"),
        ("support/cx/core/read.hpp", "src/cx/core/read.hpp"),
        ("support/cx/core/write.hpp", "src/cx/core/write.hpp"),
        ("support/cx/core/static_vec.hpp", "src/cx/core/static_vec.hpp"),
        ("support/cx/core/ring.hpp", "src/cx/core/ring.hpp"),
    ),
)

SYNCED_HEADERS = ACTIVE_RELEASE.synced_headers
EXPECTED_PACKAGE_SRC_FILES = ACTIVE_RELEASE.expected_src_files

PACKAGE_METADATA_NAMES: frozenset[str] = frozenset(
    {"cx.toml", "LICENSE", "LICENSE.md", "LICENSE.txt", "COPYING", "NOTICE"}
)

SEMVER_RE = re.compile(r"^(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)$")
PROJECT_ID_RE = re.compile(r"^[a-z][a-zA-Z0-9_-]{0,62}$")
ALLOWED_CPP_MODES = frozenset({23, 26, 29})
FILE_ATTRIBUTE_REPARSE_POINT = getattr(stat, "FILE_ATTRIBUTE_REPARSE_POINT", 0x400)


def is_package_metadata(name: str) -> bool:
    return name in PACKAGE_METADATA_NAMES or (name.startswith("cx.") and name.endswith(".toml"))


def sha256_bytes(data: bytes) -> str:
    return sha256(data).hexdigest()


def lstat_or_none(path: Path) -> os.stat_result | None:
    try:
        return os.lstat(path)
    except FileNotFoundError:
        return None


def is_link_or_reparse(path: Path, st: os.stat_result) -> bool:
    if stat.S_ISLNK(st.st_mode) or path.is_symlink():
        return True
    is_junction = getattr(os.path, "isjunction", None)
    if is_junction is not None and is_junction(path):
        return True
    attrs = getattr(st, "st_file_attributes", 0)
    if attrs & FILE_ATTRIBUTE_REPARSE_POINT:
        return True
    return False


def preflight_root(root: Path) -> Path:
    st = lstat_or_none(root)
    if st is None:
        raise ValueError(f"checkout root does not exist: {root}")
    if is_link_or_reparse(root, st):
        raise ValueError(f"checkout root must not be a symlink or reparse point: {root}")
    if not stat.S_ISDIR(st.st_mode):
        raise ValueError(f"checkout root is not a directory: {root}")
    return root.resolve(strict=True)


def preflight_path_chain(
    root: Path,
    root_resolved: Path,
    rel_posix: str,
    *,
    expect_exists: bool,
    is_dir: bool,
    allow_missing_parents: bool,
    label: str,
) -> Path:
    """Validate every path component from root down to rel_posix without following links."""
    parts = Path(rel_posix).parts
    if not parts or any(part in ("", ".", "..") for part in parts) or Path(rel_posix).is_absolute():
        raise ValueError(f"invalid relative path for {label}: {rel_posix!r}")

    cur = root
    for idx, part in enumerate(parts):
        cur = cur / part
        is_last = idx == len(parts) - 1
        st = lstat_or_none(cur)
        if st is None:
            if is_last:
                if expect_exists:
                    raise ValueError(f"missing {label}: {cur}")
                return cur
            if not allow_missing_parents:
                raise ValueError(f"missing parent directory for {label}: {cur}")
            return root.joinpath(*parts)

        if is_link_or_reparse(cur, st):
            raise ValueError(
                f"refusing symlink/junction/reparse point in path for {label}: {cur}"
            )

        want_dir = is_dir if is_last else True
        if want_dir:
            if not stat.S_ISDIR(st.st_mode):
                raise ValueError(f"expected regular directory in path for {label}: {cur}")
        else:
            if not stat.S_ISREG(st.st_mode):
                raise ValueError(f"expected regular file for {label}: {cur}")

        resolved = cur.resolve(strict=True)
        if not resolved.is_relative_to(root_resolved):
            raise ValueError(f"{label} escapes canonical checkout root {root_resolved}: {cur}")

    return cur


def validate_safe_source_spec(source: object, *, label: str) -> tuple[str, str]:
    if not isinstance(source, dict):
        raise ValueError(f"{label} missing source object")
    project = source.get("project")
    if not isinstance(project, str) or not PROJECT_ID_RE.match(project):
        raise ValueError(
            f"{label} source.project must match {PROJECT_ID_RE.pattern}, got {project!r}"
        )
    rel_path = source.get("path")
    if not isinstance(rel_path, str) or not rel_path or "\\" in rel_path or rel_path.startswith("/"):
        raise ValueError(f"{label} source.path invalid: {rel_path!r}")
    if rel_path != ".":
        parts = rel_path.split("/")
        if any(p in ("", ".", "..") for p in parts):
            raise ValueError(f"{label} source.path invalid segments: {rel_path!r}")
    return project, rel_path


def parse_and_validate_manifest(
    manifest_path: Path,
    *,
    expected_version: str | None = None,
) -> dict[str, object]:
    try:
        doc = tomllib.loads(manifest_path.read_bytes().decode("utf-8"))
    except Exception as exc:
        raise ValueError(f"failed to parse {manifest_path}: {exc}") from exc

    pkg = doc.get("package")
    if not isinstance(pkg, dict):
        raise ValueError(f"{manifest_path}: cx.toml missing [package] table")

    name = pkg.get("name")
    if name != "cxcore":
        raise ValueError(f"{manifest_path}: package.name must be 'cxcore', got {name!r}")

    version = pkg.get("version")
    if not isinstance(version, str) or not SEMVER_RE.match(version):
        raise ValueError(f"{manifest_path}: package.version must be x.y.z semver, got {version!r}")
    if expected_version is not None and version != expected_version:
        raise ValueError(
            f"{manifest_path}: package.version mismatch: expected {expected_version!r}, got {version!r}"
        )

    cpp = pkg.get("cpp")
    if isinstance(cpp, bool) or not isinstance(cpp, int) or cpp not in ALLOWED_CPP_MODES:
        raise ValueError(
            f"{manifest_path}: package.cpp must be one of {sorted(ALLOWED_CPP_MODES)}, got {cpp!r}"
        )

    exports = pkg.get("exports")
    if (
        not isinstance(exports, list)
        or not exports
        or not all(isinstance(item, str) and item for item in exports)
    ):
        raise ValueError(
            f"{manifest_path}: package.exports must be a non-empty list of strings, got {exports!r}"
        )
    if exports != ["cx.core"]:
        raise ValueError(f"{manifest_path}: package.exports must be ['cx.core'], got {exports!r}")

    license_id = pkg.get("license")
    if license_id != "Apache-2.0":
        raise ValueError(
            f"{manifest_path}: package.license must be 'Apache-2.0', got {license_id!r}"
        )

    if "consumer-cpp" in pkg:
        modes = pkg["consumer-cpp"]
        if (
            not isinstance(modes, list)
            or not modes
            or any(isinstance(m, bool) or not isinstance(m, int) for m in modes)
            or len(set(modes)) != len(modes)
            or any(m not in ALLOWED_CPP_MODES or m < cpp for m in modes)
            or cpp not in modes
        ):
            raise ValueError(
                f"{manifest_path}: package.consumer-cpp invalid for cpp={cpp}: {modes!r}"
            )

    safety = doc.get("safety")
    if not isinstance(safety, dict) or safety.get("mode") != "strict":
        raise ValueError(f"{manifest_path}: [safety] must declare mode = 'strict', got {safety!r}")

    for forbidden in ("dependencies", "build-dependencies", "dev-dependencies", "native", "generate"):
        if forbidden in doc and doc[forbidden]:
            raise ValueError(
                f"{manifest_path}: cxcore must remain dependency-free/native-free; unexpected [{forbidden}]"
            )

    return {
        "name": name,
        "version": version,
        "cpp": cpp,
        "exports": exports,
        "license": license_id,
        "consumerCpp": pkg.get("consumer-cpp"),
        "safetyMode": safety["mode"],
    }


def validate_index_releases(index_doc: dict[str, object]) -> dict[str, dict[str, object]]:
    """Validate cxcore package structure and ALL release entries in cx-index/index.json."""
    if not isinstance(index_doc, dict) or index_doc.get("format") != "cx-index/1":
        raise ValueError(f"unexpected index format: {index_doc.get('format')!r}")
    packages = index_doc.get("packages")
    if not isinstance(packages, dict):
        raise ValueError("cx-index/index.json missing packages object")
    if "cxcore" not in packages:
        raise ValueError("cxcore entry missing from cx-index/index.json")

    pkg = packages["cxcore"]
    if not isinstance(pkg, dict):
        raise ValueError("cx-index/index.json packages.cxcore must be an object")
    if pkg.get("owner") != "cx":
        raise ValueError(
            f"cxcore owner mismatch in index.json: expected 'cx', got {pkg.get('owner')!r}"
        )

    versions = pkg.get("versions")
    if not isinstance(versions, list) or not versions:
        raise ValueError("cxcore has no versions in cx-index/index.json")

    by_version: dict[str, dict[str, object]] = {}
    seen_roots: dict[tuple[str, str], str] = {}
    for idx, rec in enumerate(versions):
        if not isinstance(rec, dict):
            raise ValueError(f"cxcore versions[{idx}] must be an object")
        ver = rec.get("version")
        if not isinstance(ver, str) or not SEMVER_RE.match(ver):
            raise ValueError(f"cxcore versions[{idx}] invalid version: {ver!r}")
        if ver in by_version:
            raise ValueError(f"duplicate cxcore release version in index.json: {ver!r}")
        if rec.get("dependencies") != {}:
            raise ValueError(
                f"cxcore@{ver} index dependencies must be empty {{}}, got {rec.get('dependencies')!r}"
            )
        metadata_target = rec.get("metadataTarget")
        if not isinstance(metadata_target, str) or not metadata_target:
            raise ValueError(
                f"cxcore@{ver} index metadataTarget must be a non-empty string, got {metadata_target!r}"
            )
        proj, rel_path = validate_safe_source_spec(rec.get("source"), label=f"cxcore@{ver}")
        root_key = (proj, rel_path)
        if root_key in seen_roots:
            raise ValueError(
                f"cxcore@{ver} shares source root {root_key} with cxcore@{seen_roots[root_key]}"
            )
        seen_roots[root_key] = ver
        by_version[ver] = rec

    expected_versions = set(PUBLISHED_RELEASES.keys()) | {ACTIVE_RELEASE.version}
    actual_versions = set(by_version.keys())
    if actual_versions != expected_versions:
        missing = sorted(expected_versions - actual_versions)
        extra = sorted(actual_versions - expected_versions)
        raise ValueError(
            f"cxcore index release set mismatch: missing={missing} unexpected={extra}"
        )
    return by_version


def validate_release_against_manifest(
    release: dict[str, object],
    manifest: dict[str, object],
    *,
    expected_project: str,
    expected_path: str,
    label: str,
) -> None:
    if release.get("version") != manifest["version"]:
        raise ValueError(
            f"{label} cx.toml/index.json version mismatch: "
            f"cx.toml={manifest['version']!r} index={release.get('version')!r}"
        )
    if release.get("cpp") != manifest["cpp"]:
        raise ValueError(
            f"{label} cx.toml/index.json cpp mismatch: "
            f"cx.toml={manifest['cpp']!r} index={release.get('cpp')!r}"
        )
    if release.get("exports") != manifest["exports"]:
        raise ValueError(
            f"{label} cx.toml/index.json exports mismatch: "
            f"cx.toml={manifest['exports']!r} index={release.get('exports')!r}"
        )
    proj, rel_path = validate_safe_source_spec(release.get("source"), label=label)
    if proj != expected_project:
        raise ValueError(
            f"{label} index source.project mismatch: expected {expected_project!r}, got {proj!r}"
        )
    if rel_path != expected_path:
        raise ValueError(
            f"{label} index source.path mismatch: expected {expected_path!r}, got {rel_path!r}"
        )


def compute_source_inventory(
    root: Path,
    root_resolved: Path,
    package_dir: Path,
    *,
    reject_any_unlisted_top_level: bool = False,
) -> tuple[dict[str, str], str]:
    """Compute per-file SHA-256 inventory and package source digest matching src/index.cpp."""
    pkg_rel = package_dir.relative_to(root).as_posix()
    preflight_path_chain(
        root,
        root_resolved,
        pkg_rel,
        expect_exists=True,
        is_dir=True,
        allow_missing_parents=False,
        label=f"package directory ({pkg_rel})",
    )

    digests: dict[str, str] = {}
    for entry in sorted(package_dir.iterdir(), key=lambda p: p.name):
        rel = entry.relative_to(root).as_posix()
        if entry.name == "src":
            continue
        if is_package_metadata(entry.name):
            preflight_path_chain(
                root,
                root_resolved,
                rel,
                expect_exists=True,
                is_dir=False,
                allow_missing_parents=False,
                label=f"package metadata ({rel})",
            )
            digests[entry.name] = sha256_bytes(entry.read_bytes())
        elif reject_any_unlisted_top_level:
            raise ValueError(
                f"unexpected top-level entry in immutable published package {pkg_rel}: {entry.name}"
            )

    src_rel = f"{pkg_rel}/src"
    src_dir = preflight_path_chain(
        root,
        root_resolved,
        src_rel,
        expect_exists=True,
        is_dir=True,
        allow_missing_parents=False,
        label=f"package src directory ({src_rel})",
    )

    for dirpath, dirnames, filenames in os.walk(src_dir, followlinks=False):
        cur_dir = Path(dirpath)
        dirnames.sort()
        filenames.sort()
        for dname in dirnames:
            child_dir = cur_dir / dname
            preflight_path_chain(
                root,
                root_resolved,
                child_dir.relative_to(root).as_posix(),
                expect_exists=True,
                is_dir=True,
                allow_missing_parents=False,
                label="package src subdirectory",
            )
        for fname in filenames:
            child_file = cur_dir / fname
            preflight_path_chain(
                root,
                root_resolved,
                child_file.relative_to(root).as_posix(),
                expect_exists=True,
                is_dir=False,
                allow_missing_parents=False,
                label="package source",
            )
            rel_in_pkg = child_file.relative_to(package_dir).as_posix()
            digests[rel_in_pkg] = sha256_bytes(child_file.read_bytes())

    canonical = json.dumps(digests, separators=(",", ":"), sort_keys=True).encode("utf-8")
    return digests, sha256_bytes(canonical)


def verify_published_release(
    root: Path,
    root_resolved: Path,
    spec: PublishedReleaseSpec,
    release_rec: dict[str, object],
) -> dict[str, object]:
    """Strictly read-only verification of an immutable published release.

    Called in Phase 1 before ANY write so any tampering with historical package
    files, manifests, or index records aborts cleanly without mutating anything.
    """
    label = f"published cxcore@{spec.version}"
    expected_record = {
        "version": spec.version,
        "cpp": spec.cpp,
        "exports": list(spec.exports),
        "dependencies": {},
        "metadataTarget": spec.metadata_target,
        "source": {
            "project": spec.source_project,
            "path": spec.source_path,
            "sha256": spec.source_sha256,
        },
    }
    if release_rec != expected_record:
        raise ValueError(
            f"immutable {label} index release record changed; "
            "published releases cannot be rewritten — create a new version instead"
        )
    pkg_dir = preflight_path_chain(
        root,
        root_resolved,
        spec.package_rel,
        expect_exists=True,
        is_dir=True,
        allow_missing_parents=False,
        label=f"{label} package directory",
    )
    manifest_path = preflight_path_chain(
        root,
        root_resolved,
        f"{spec.package_rel}/cx.toml",
        expect_exists=True,
        is_dir=False,
        allow_missing_parents=False,
        label=f"{label} cx.toml",
    )
    manifest = parse_and_validate_manifest(manifest_path, expected_version=spec.version)
    if manifest["cpp"] != spec.cpp:
        raise ValueError(f"{label} cpp mismatch: expected {spec.cpp}, got {manifest['cpp']}")
    if tuple(manifest["exports"]) != spec.exports:
        raise ValueError(
            f"{label} exports mismatch: expected {list(spec.exports)}, got {manifest['exports']}"
        )

    validate_release_against_manifest(
        release_rec,
        manifest,
        expected_project=spec.source_project,
        expected_path=spec.source_path,
        label=label,
    )

    pinned_sha = release_rec.get("source", {}).get("sha256")
    if pinned_sha != spec.source_sha256:
        raise ValueError(
            f"immutable {label} index source.sha256 tampered/drifted "
            f"(index={pinned_sha!r} != published={spec.source_sha256!r}); "
            "published releases cannot be rewritten — create a new version instead"
        )

    inventory, actual_sha = compute_source_inventory(
        root, root_resolved, pkg_dir, reject_any_unlisted_top_level=True
    )
    expected_keys = set(spec.expected_files.keys())
    actual_keys = set(inventory.keys())
    if actual_keys != expected_keys:
        missing = sorted(expected_keys - actual_keys)
        extra = sorted(actual_keys - expected_keys)
        raise ValueError(
            f"immutable {label} file inventory changed (missing={missing}, extra={extra}); "
            "published releases are read-only — place new files in a new version instead"
        )

    for rel, expected_file_sha in sorted(spec.expected_files.items()):
        actual_file_sha = inventory[rel]
        if actual_file_sha != expected_file_sha:
            raise ValueError(
                f"immutable {label} file {rel!r} modified "
                f"({actual_file_sha[:12]} != {expected_file_sha[:12]}); "
                "published releases cannot be rewritten — create a new version instead"
            )

    if actual_sha != spec.source_sha256:
        raise ValueError(
            f"immutable {label} source digest mismatch "
            f"(actual={actual_sha} != published={spec.source_sha256})"
        )

    return {
        "version": spec.version,
        "status": "immutable_verified",
        "sourceProject": spec.source_project,
        "sourcePath": spec.source_path,
        "packageDir": spec.package_rel,
        "cpp": manifest["cpp"],
        "exports": manifest["exports"],
        "metadataTarget": release_rec["metadataTarget"],
        "sourceSha256": actual_sha,
        "inventory": inventory,
    }


def check_or_sync(root: Path, *, write: bool) -> dict[str, object]:
    root_resolved = preflight_root(root)
    active = ACTIVE_RELEASE
    active_published = active.version in PUBLISHED_RELEASES
    # A current published version has exactly the same immutable status as older ones.
    # Disable the mutation phase entirely, even for an explicit --write invocation.
    write = write and not active_published
    remedy = (
        "published current release cannot be rewritten — create a new version instead"
        if active_published else "run tools/sync_cxcore.py --write"
    )
    pkg_rel = active.package_rel

    # === PHASE 1: FULL READ-ONLY PREFLIGHT OF INDEX, ALL PUBLISHED RELEASES, & ACTIVE RELEASE ===
    # No mkdir, copy, or write may occur anywhere in Phase 1.
    index_path = preflight_path_chain(
        root,
        root_resolved,
        "cx-index/index.json",
        expect_exists=True,
        is_dir=False,
        allow_missing_parents=False,
        label="cx-index/index.json",
    )
    raw_index_bytes = index_path.read_bytes()
    try:
        index_doc = json.loads(raw_index_bytes.decode("utf-8"))
    except Exception as exc:
        raise ValueError(f"failed to parse {index_path}: {exc}") from exc

    releases_by_version = validate_index_releases(index_doc)

    # 1a. Verify EVERY immutable published historical release BEFORE anything else.
    published_reports: dict[str, dict[str, object]] = {}
    preserved_published_records: dict[str, str] = {}
    for ver in sorted(PUBLISHED_RELEASES.keys()):
        pub_spec = PUBLISHED_RELEASES[ver]
        pub_rec = releases_by_version[ver]
        published_reports[ver] = verify_published_release(root, root_resolved, pub_spec, pub_rec)
        preserved_published_records[ver] = json.dumps(pub_rec, sort_keys=True, separators=(",", ":"))

    # 1b. Preflight active package directory, inputs, destinations, and metadata.
    active_release_rec = releases_by_version[active.version]
    package_dir = preflight_path_chain(
        root,
        root_resolved,
        pkg_rel,
        expect_exists=True,
        is_dir=True,
        allow_missing_parents=False,
        label=f"active cxcore@{active.version} package directory",
    )
    preflight_path_chain(
        root,
        root_resolved,
        f"{pkg_rel}/src",
        expect_exists=True,
        is_dir=True,
        allow_missing_parents=False,
        label=f"active cxcore@{active.version} src directory",
    )
    manifest_path = preflight_path_chain(
        root,
        root_resolved,
        f"{pkg_rel}/cx.toml",
        expect_exists=True,
        is_dir=False,
        allow_missing_parents=False,
        label=f"active cxcore@{active.version} cx.toml",
    )
    preflight_path_chain(
        root,
        root_resolved,
        f"{pkg_rel}/src/cx.core.cppm",
        expect_exists=True,
        is_dir=False,
        allow_missing_parents=False,
        label=f"active cxcore@{active.version} cx.core.cppm",
    )
    license_ref = preflight_path_chain(
        root,
        root_resolved,
        "cx-index/sources/cx-model/LICENSE",
        expect_exists=True,
        is_dir=False,
        allow_missing_parents=False,
        label="reference LICENSE",
    )
    license_dst = preflight_path_chain(
        root,
        root_resolved,
        f"{pkg_rel}/LICENSE",
        expect_exists=not write,
        is_dir=False,
        allow_missing_parents=False,
        label=f"active cxcore@{active.version} LICENSE",
    )

    for dir_rel in (f"{pkg_rel}/src/cx", f"{pkg_rel}/src/cx/core"):
        preflight_path_chain(
            root,
            root_resolved,
            dir_rel,
            expect_exists=not write,
            is_dir=True,
            allow_missing_parents=write,
            label="destination header directory",
        )

    staged_headers: list[tuple[str, str, Path, bytes, str]] = []
    for src_rel, dst_rel in active.synced_headers:
        src_path = preflight_path_chain(
            root,
            root_resolved,
            src_rel,
            expect_exists=True,
            is_dir=False,
            allow_missing_parents=False,
            label="authoritative header",
        )
        dst_path = preflight_path_chain(
            root,
            root_resolved,
            f"{pkg_rel}/{dst_rel}",
            expect_exists=not write,
            is_dir=False,
            allow_missing_parents=write,
            label="synced package header",
        )
        src_bytes = src_path.read_bytes()
        staged_headers.append((src_rel, dst_rel, dst_path, src_bytes, sha256_bytes(src_bytes)))

    # Preflight existing active src/ tree to reject links/reparse dirs or stray files before Phase 2.
    src_dir = package_dir / "src"
    for dirpath, dirnames, filenames in os.walk(src_dir, followlinks=False):
        cur_dir = Path(dirpath)
        dirnames.sort()
        filenames.sort()
        for dname in dirnames:
            preflight_path_chain(
                root,
                root_resolved,
                (cur_dir / dname).relative_to(root).as_posix(),
                expect_exists=True,
                is_dir=True,
                allow_missing_parents=False,
                label="existing active package src subdirectory",
            )
        for fname in filenames:
            child_file = cur_dir / fname
            preflight_path_chain(
                root,
                root_resolved,
                child_file.relative_to(root).as_posix(),
                expect_exists=True,
                is_dir=False,
                allow_missing_parents=False,
                label="existing active package source",
            )
            rel_in_pkg = child_file.relative_to(package_dir).as_posix()
            if rel_in_pkg not in active.expected_src_files:
                raise ValueError(
                    f"unexpected file in active cxcore@{active.version} src inventory: {rel_in_pkg}"
                )

    manifest = parse_and_validate_manifest(manifest_path, expected_version=active.version)
    validate_release_against_manifest(
        active_release_rec,
        manifest,
        expected_project=active.source_project,
        expected_path=active.source_path,
        label=f"active cxcore@{active.version}",
    )
    license_bytes = license_ref.read_bytes()

    preserved_other_packages = {
        k: v for k, v in index_doc["packages"].items() if k != "cxcore"
    }
    preserved_bindings = index_doc.get("bindings")

    if not write:
        if license_dst.read_bytes() != license_bytes:
            raise ValueError(
                f"active cxcore@{active.version} LICENSE drifts from Apache-2.0 reference; "
                f"{remedy}"
            )
        synced_records: dict[str, dict[str, str]] = {}
        for src_rel, dst_rel, dst_path, src_bytes, src_hash in staged_headers:
            dst_bytes = dst_path.read_bytes()
            if dst_bytes != src_bytes:
                raise ValueError(
                    f"drift detected in active cxcore@{active.version}: {dst_rel} differs from "
                    f"authoritative {src_rel} ({sha256_bytes(dst_bytes)[:12]} != {src_hash[:12]}); "
                    f"{remedy}"
                )
            synced_records[dst_rel] = {"source": src_rel, "sha256": src_hash}

        inventory, source_sha256 = compute_source_inventory(root, root_resolved, package_dir)
        actual_src = {k for k in inventory if k.startswith("src/")}
        if actual_src != active.expected_src_files:
            missing = sorted(active.expected_src_files - actual_src)
            extra = sorted(actual_src - active.expected_src_files)
            raise ValueError(
                f"unexpected active cxcore@{active.version} src inventory: "
                f"missing={missing} extra={extra}"
            )

        pinned_sha = active_release_rec.get("source", {}).get("sha256")
        if pinned_sha != source_sha256:
            raise ValueError(
                f"cx-index/index.json active cxcore@{active.version} source.sha256 drift: "
                f"index={pinned_sha} actual={source_sha256}; "
                f"{remedy}"
            )

        active_report = {
            "version": active.version,
            "sourceProject": active.source_project,
            "sourcePath": active.source_path,
            "packageDir": pkg_rel,
            "cpp": manifest["cpp"],
            "exports": manifest["exports"],
            "metadataTarget": active_release_rec["metadataTarget"],
            "sourceSha256": source_sha256,
            "inventory": inventory,
            "syncedHeaders": synced_records,
        }
        return {
            "format": "cxcore-sync/2",
            "status": "ok",
            "package": manifest["name"],
            "version": active.version,
            "sourceProject": active.source_project,
            "cpp": manifest["cpp"],
            "exports": manifest["exports"],
            "metadataTarget": active_release_rec["metadataTarget"],
            "sourceSha256": source_sha256,
            "inventory": inventory,
            "syncedHeaders": synced_records,
            "active": active_report,
            "activePublished": active_published,
            "published": published_reports,
        }

    # === PHASE 2: WRITE ACTIVE RELEASE ONLY (AFTER ALL HISTORICAL & ACTIVE PREFLIGHT SUCCEEDED) ===
    for dir_rel in (f"{pkg_rel}/src/cx", f"{pkg_rel}/src/cx/core"):
        d = root / dir_rel
        if lstat_or_none(d) is None:
            d.mkdir(parents=False, exist_ok=False)

    if lstat_or_none(license_dst) is None or license_dst.read_bytes() != license_bytes:
        license_dst.write_bytes(license_bytes)

    synced_records = {}
    for src_rel, dst_rel, dst_path, src_bytes, src_hash in staged_headers:
        if lstat_or_none(dst_path) is None or dst_path.read_bytes() != src_bytes:
            dst_path.write_bytes(src_bytes)
        synced_records[dst_rel] = {"source": src_rel, "sha256": src_hash}

    inventory, source_sha256 = compute_source_inventory(root, root_resolved, package_dir)
    actual_src = {k for k in inventory if k.startswith("src/")}
    if actual_src != active.expected_src_files:
        missing = sorted(active.expected_src_files - actual_src)
        extra = sorted(actual_src - active.expected_src_files)
        raise ValueError(
            f"unexpected active cxcore@{active.version} src inventory: "
            f"missing={missing} extra={extra}"
        )

    if active_release_rec["source"].get("sha256") != source_sha256:
        active_release_rec["source"]["sha256"] = source_sha256
        # Guarantee unrelated packages, bindings, and ALL published historical releases are untouched.
        assert {k: v for k, v in index_doc["packages"].items() if k != "cxcore"} == preserved_other_packages
        assert index_doc.get("bindings") == preserved_bindings
        for ver, snap_json in preserved_published_records.items():
            cur_json = json.dumps(releases_by_version[ver], sort_keys=True, separators=(",", ":"))
            assert cur_json == snap_json, f"historical cxcore@{ver} record mutated unexpectedly"
        index_path.write_text(
            json.dumps(index_doc, indent=2, sort_keys=True) + "\n",
            encoding="utf-8",
            newline="\n",
        )

    active_report = {
        "version": active.version,
        "sourceProject": active.source_project,
        "sourcePath": active.source_path,
        "packageDir": pkg_rel,
        "cpp": manifest["cpp"],
        "exports": manifest["exports"],
        "metadataTarget": active_release_rec["metadataTarget"],
        "sourceSha256": source_sha256,
        "inventory": inventory,
        "syncedHeaders": synced_records,
    }
    return {
        "format": "cxcore-sync/2",
        "status": "ok",
        "package": manifest["name"],
        "version": active.version,
        "sourceProject": active.source_project,
        "cpp": manifest["cpp"],
        "exports": manifest["exports"],
        "metadataTarget": active_release_rec["metadataTarget"],
        "sourceSha256": source_sha256,
        "inventory": inventory,
        "syncedHeaders": synced_records,
        "active": active_report,
        "activePublished": active_published,
        "published": published_reports,
    }


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--write",
        action="store_true",
        help="sync an unpublished active version; a published current version is verified with zero writes",
    )
    parser.add_argument("--root", type=Path, default=ROOT, help="repository root to check/sync")
    parser.add_argument("--json", action="store_true", help="emit JSON inventory report")
    args = parser.parse_args()
    try:
        report = check_or_sync(args.root.absolute(), write=args.write)
    except ValueError as exc:
        suffix = (
            "; current release is sealed: create a new version instead of rewriting it"
            if ACTIVE_RELEASE.version in PUBLISHED_RELEASES else ""
        )
        print(f"ERROR: {exc}{suffix}", file=sys.stderr)
        return 1
    if args.json:
        print(json.dumps(report, indent=2))
    else:
        pub_summary = ", ".join(
            f"{v}={info['sourceSha256'][:12]}" for v, info in sorted(report["published"].items())
        )
        print(
            f"cxcore sync {report['status']}: active {report['version']} "
            f"({len(report['inventory'])} files, sha256={report['sourceSha256']}); "
            f"published [{pub_summary}]"
        )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
