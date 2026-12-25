# Canonical SQLite explicit native index yank and restoration (01.27/01.29 draft)

The existing native `src/catalog_native_compat.cpp` output copies raw release into
package.release, derives observed.yanked and package.yanked (defaults false if
the original flag is omitted), and marks resolverAuthorized=false. New trusted
`cx-index/db/native_index_view.py` adapts the actual metadata view to a
registry-qualified stable release ID, explicit caller-supplied local snapshot
and source scope, preserving nativeId/indexRecordId and raw release fields.
`lifecycle_projection.native_yank_state` accepts only actual native-shaped
cx-index/1 evidence: registry/provider, source path, token, metadata-only,
observed/package flags and original release flag all consistent. Yank is an
explicit existing source fact; repeated observation of the same yank is not
another event. A missing flag after yank cannot restore (the converter's
default false is not proof); restoration requires explicit original false.
Unknown/foreign source remains unsupported, no inferred deletion, no material.

Primary [Cargo yank documentation](https://doc.rust-lang.org/cargo/commands/cargo-yank.html)
distinguishes withdrawal state from deletion; this implementation supports only
CX's own native explicit `yanked` field, not Cargo registry parity or other
providers. Canonical SQLite stores yanked state separate from record identity,
with explicit upstream receipt at exact accepted checkpoint; pinned active
export omits yanked releases and retains their history. No schema changes.

Unit uses fixed native-shaped evidence to validate false vs absent/conflict
and rollback. Independent instrumentation uses actual existing CX native-index
conversion on four test-local cx-index/1 snapshots, canonical SQLite publish,
receipt and pinned export; not actual upstream or material. Source/test/draft
ready before test. Actual Linux SQLite unit and genuine v18 native-index conversion/SQLite publication trace both passed (2/2 exit0); directly affected existing Conda lifecycle unit and trace also passed (2/2 additional). Fixed A observed B yank C repeated yank D explicit restore gave exactly B/D lifecycle events and preserved yanked history, denied all four material observations. Conflicting flags and absent restore flag failed actual transactions. No real upstream claim.
