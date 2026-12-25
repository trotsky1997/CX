# M1 CX source recovery after cloud reset

Fresh clone of milestone/0.1.0-m1; reconstructed from persistent Library
patches only. This is **source recovery**, not a new test execution, hash
verification or baseline. No deployment/publication. CXC restored separately.
Roadmap diffs handled independently; all original historical evidence remains
scoped to its original executions. The documentation four-part acceptance
drafts and explicit DAPO waiver preserved as source; no new marks here.

## Artifact record

| Artifact number | Name | Recovery outcome |
| --- | --- | --- |
| 001 | `cx-gpui-word-redo-recovery.patch` | applied |
| 003 | `cx-native-workspace-capnp-recovery.patch` | applied |
| 004 | `cx-test-shard-aggregate-recovery.patch` | applied |
| 005 | `cx-native-dogfood-recovery.patch` | applied |
| 007 | `cx-user-project-incremental-compile.patch` | applied |
| 008 | `cx-native-language-policy-recovery.patch` | applied |
| 009 | `cx-compile-performance-research-roadmap.patch` | applied |
| 012 | `cx-native-manifest-overlay-recovery.patch` | applied |
| 013 | `cx-strict-development-roadmap.patch` | applied |
| 016 | `cx-native-named-graph-recovery.patch` | applied |
| 017 | `cx-native-module-features-recovery.patch` | applied |
| 019 | `cx-core-ipc-dogfood-recovery.patch` | applied |
| 021 | `cx-optional-fact-consumer-recovery.patch` | applied |
| 023 | `cx-conditional-incremental.patch` | applied |
| 026 | `CX-roadmap-recovery-delivery-plan-tested.patch` | applied |
| 028 | `cx-native-fact-import-test-package.patch` | applied |
| 029 | `cx-native-fact-import-dogfood-pass.patch` | applied |
| 030 | `cx-host-link-missing-implementations.patch` | applied |
| 031 | `cx-native-interface-lifetime-fix.patch` | applied |
| 032 | `cx-named-native-test-root.patch` | all recoverable non-roadmap hunks; see limitations |
| 033 | `cx-new-host-named-cli-tested.patch` | all recoverable non-roadmap hunks; see limitations |
| 036 | `cx-cxc-joint-optional-pass.patch` | all recoverable non-roadmap hunks; see limitations |
| 037 | `cx-workspace-registry-test-sources.patch` | applied |
| 038 | `cx-registry-lint-ipc-fmt-corrections.patch` | applied |
| 039 | `cx-core-logging-registry-evidence.patch` | all recoverable non-roadmap hunks; see limitations |
| 040 | `cx-v5-real-native-and-header-evidence.patch` | all recoverable non-roadmap hunks; see limitations |
| 041 | `cx-seven-registry-packages-pass.patch` | all recoverable non-roadmap hunks; see limitations |
| 043 | `cx-astra-cps-cli-tested.patch` | all recoverable non-roadmap hunks; see limitations |
| 047 | `cx-astra-fmt-positional-tested.patch` | all recoverable non-roadmap hunks; see limitations |
| 048 | `cx-astra-http-module-trailer.patch` | applied |
| 050 | `cx-astra-capnp-protocol-evidence.patch` | all recoverable non-roadmap hunks; see limitations |
| 052 | `cx-astra-ctu-lookup-pass.patch` | applied |
| 053 | `cx-t4-device-unit-observed-failure.patch` | all recoverable non-roadmap hunks; see limitations |
| 056 | `cx-astra-flow-t4-pass.patch` | all recoverable non-roadmap hunks; see limitations |
| 057 | `cx-astra-catalog-flow-pass.patch` | all recoverable non-roadmap hunks; see limitations |
| 058 | `cx-astra-catalog-publication-pass.patch` | all recoverable non-roadmap hunks; see limitations |
| 061 | `cx-astra-xmake-migration-evidence.patch` | all recoverable non-roadmap hunks; see limitations |
| 064 | `cx-cli-detailed-roadmap.patch` | all recoverable non-roadmap hunks; see limitations |
| 068 | `cx-pattern-optional-json.patch` | applied |
| 078 | `cx-cli-paths-help-tested.patch` | applied |
| 079 | `cx-catalog-registry-tested.patch` | applied |
| 087 | `cx-bun-docs-roadmap.patch` | applied |
| 089 | `cx-manual-bilingual-tested.patch` | applied |
| 092 | `cx-doc-site-navigation-tested.patch` | applied |
| 104 | `cx-public-api-index-contract-tested.patch` | applied |
| 115 | `cx-public-api-viewer-commit.patch` | applied |
| 116 | `cx-pattern-metadata-integrated-tested.patch` | applied |
| 118 | `cx-doc-site-browser-commit.patch` | applied |
| 124 | `cx-cli-p1-manifest-ownership-tested.patch` | applied |
| 125 | `cx-four-part-doc-gate.patch` | applied |
| 132 | `cx-doc-ci-tested.patch` | applied |
| 135 | `cx-cli-reference-and-drafts-tested.patch` | applied |
| 137 | `cx-catalog-api-drafts.patch` | applied |
| 140 | `cx-04a-32a-13a-drafts.patch` | applied |
| 147 | `cps-28-drafts.patch` | applied |
| 149 | `cx-cps-conditional-four-part-tested.patch` | applied |
| 154 | `cx-19B-dap-loaded-sources-host-tested.patch` | all recoverable non-roadmap hunks; see limitations |
| 156 | `cx-editor-wire-four-part-tested.patch` | applied |
| 160 | `cx-dapo-waiver-roadmap.patch` | applied |
| 161 | `cx-cli-p1-directory-host-tested.patch` | applied |
| 163 | `cx-v8-dogfood-draft.patch` | applied |
| 175 | `cx-v8-resume-draft.patch` | applied |
| 176 | `cx-cps-header-install-four-part-tested.patch` | applied |
| 178 | `cx-18a-core-relative-split-commit.patch` | applied |
| 182 | `cx-18b-http-trailer-budget-tested.patch` | applied |
| 183 | `cx-16a-model-json-owned-tested(1).patch` | applied |
| 186 | `cx-31-native-test-guides(1).patch` | applied |
| 187 | `cx-31-stream-state-integrated.patch` | applied |
| 188 | `cx-30-logging-guides.patch` | applied |
| 189 | `cx-30-async-guide.patch` | applied |
| 190 | `cx-30-logging-integrated-tested.patch` | applied |
| 191 | `cx-21-lint-scope-integrated-tested.patch` | applied |
| 192 | `cx-24-range-integrated-tested.patch` | applied |
| 193 | `cx-32b-ref-siblings-integrated-tested.patch` | applied |
| 194 | `cx-28b-diagnostic-integrated-unit-tested.patch` | applied |
| 195 | `cx-22-dwarf-abbrev-integrated-tested.patch` | applied |
| 198 | `cx-manifest-path-and-cps-cli-tested.patch` | applied |
| 199 | `cx-v9-dogfood-draft.patch` | applied |

## Superseded or unmerged proposals

- 066: superseded by integrated 78.
- 073: superseded by integrated 78.
- 077: unmerged named API source-ready; root decides.
- 085: superseded by integrated 68/116.
- 090: superseded by integrated 89.
- 100: superseded by integrated 124.
- 101: superseded by integrated 116.
- 105: superseded by integrated 104.
- 110: superseded by integrated 124.
- 111: superseded by integrated 115.
- 113: superseded by integrated 118.
- 128: superseded by tested 135.
- 148: superseded by integrated 149.
- 150: superseded by integrated 156.
- 151: superseded by tested 161.
- 171: superseded by integrated 176.
- 173: superseded by integrated 198.
- 180: superseded by integrated 194.

Roadmap-only artifacts deferred: 000, 022, 024, 060, 094, 117, 122, 134, 136, 155, 157, 162, 196.

## Recovery limitations and follow-up

- 32: src/build.cpp original hunk applied; known test first two hunks and named-root positive/negative/list method restored. Earlier conditional test body absent, reconstructed from surviving context/public feature syntax, NOT rerun. Prior missing 9d92d09 lifetime source reconstructed (two build.cpp moduleInterfaces loop temporary values + project.cpp features temporary loop); not byte-identical and NOT rerun.
- 33,36,39,40,41,43,47,50,61,53,58,57,56: all exact later evidence hunks applied in their historical dependency order; original first 32 lines unavailable; new heading explicitly identifies partial recovery and historical evidence, no reruns.
- 64: original CLI design doc supplied supplement-cli-0; restored exact base and 064 doc changes.
- 154: DAP draft doc replayed after 156 base creation; exact hunk.
- 77: untested/previously unmerged named API patch left unmerged (available raw artifact).
- branch: milestone/0.1.0-m1
- roadmap: all roadmap changes deferred to root/roadmap agent
- validation: no hash verification, builds or tests performed during recovery
