# CX Index web P0 fixture

Independent static UI source. All records are synthetic examples; there is no
database/API connection, registry ingestion, package install, deployment or
real coverage claim.

From this directory, run the dependency-free model/static fixture tests:

    node --test tests/*.test.mjs

For an explicitly loopback-only local preview:

    python3 -m http.server 8000 --bind 127.0.0.1 --directory .

The result view uses query-string route state for this static preview. Public
/search and other server routes from the product design remain future
integration. Responsive and keyboard styles are source ready, actual browser
acceptance is separate; static/model tests do not imply browser rendering,
accessibility audit, service API or production search correctness.

Optional browser fixture acceptance, only if the existing Python Playwright and
system Chromium are available:

    python3 tests/browser_fixture.py

The test creates a temporary loopback HTTP server and rejects all non-loopback
browser requests. It does not install dependencies or disable Chromium's sandbox.

Package detail fixture: search-result names open pinned query-string detail routes.
README (plain text only), versions, variants, features, dependencies and provenance
show separate observed/unknown/empty/unresolved states. Only synthetic records;
no installation command, upstream README fetch, or download. Detail Node tests
exercise source-qualified identity, snapshot, route bounds and semantic markup.

Snapshot history is a separate input-fixture browser view, using the shared
`../fixtures/snapshot-cursor-contract.json` from the same loopback origin.
To access it, serve the entire cx-index directory, then use /web/; serving only
web/ intentionally shows fixture unavailable. This is not a published snapshot
API response. Snapshot links explicitly pin input-S1/input-S2, show source
checkpoints and per-record revision/ABI. History and target scope not present
in the shared input remain unknown. No inference of withdrawal or version order.

Dependencies and dependents now have an explicitly independent synthetic
relationship fixture, separate from source catalog observations. A bounded
depth/edge projection follows only explicitly recorded matched identities in
either direction, retains unknown/unresolved observations, and reports
truncation independently of partial coverage. A labeled list and keyboard-
focusable, scrollable table show the same projected edges. This is not resolver
output, verified upstream data, or real browser/SQLite/HTTP acceptance.

Explicit API status mode (?mode=api) calls only same-origin GET
/api/v1/snapshots/current. Strict CurrentSnapshot/Coverage contract preserves
unknown, partial and zero, requires matching nested snapshot and coverage,
and displays typed values only. Failure stays in API mode, hides data and
does not load synthetic results; switch back explicitly via ?mode=fixture.
No conditional request yet (304 is an error without a prior representation).
Other API routes, actual SQLite/HTTP and browser integration await the linked
service. Node tests use an injected transport, not real HTTP.

API mode package search becomes available only after validated current snapshot.
Literal query, provider/registry and supported sort are sent to the pinned
same-origin package reader (25 rows per page). The returned cursor is opaque and
bound to the exact submitted query; Next does not read edited but unsubmitted
filters. Refresh current resets search/cursor. Failures remain explicit, not
a retry on another snapshot or synthetic fallback. Package summaries do not
imply release details, installability, target/capability support or production
ranking parity. Actual HTTP/SQLite/browser still pending; tests inject transport.

API package result names link to a pinned package summary route
(?mode=api&view=package&snapshot=...&id=...). Opaque package ID is encoded as
a single path segment; detail requests never resolve current or name aliases.
Selected-scope 422 unknown, 404 known absence, 410 unavailable snapshot and
other failures remain explicit, with retry on the same selected identity.
No release detail, inferred license, target, dependency or installation data.
Tests exercise injected transport only; real service and browser pending.

Validated API package summary now loads the native /versions release-page route
with the same pin and package ID. Opaque next cursor preserves that identity
and limit. Displays release identity, version/revision/variant, capability,
availability, yanked and returned provenance as plain metadata. The server's
stable release ID order is retained, not interpreted as version ranking; null
is unknown and installability is not inferred. Actual tests inject transport.

Release IDs in the API versions table link to a pinned release metadata page.
The raw stable ID is encoded as one segment on /api/v1/releases/{releaseId};
the expected owning package ID is checked in the response, not sent as an
unsupported query param. No artifact payload or install link. In addition to
injected tests, optional CX_INDEX_NATIVE_EVIDENCE_ROOT points at existing
unmodified native SDK App/TestClient evidence JSONL directories to replay
actual response bodies through the transport contract. The A/B current
fixture is independent of the S1 package/release chain; no real socket or
browser is tested.

API release detail also loads the direct observation page from
/releases/{releaseId}/dependencies. Role selector and opaque cursor preserve
the pin/owner/role/limit; raw group/clause/member, condition, source binding,
asserted target and unresolved state are displayed as text, never resolved.
Empty rows retain dependency-coverage-unknown: not proof of no dependencies.
No reverse/recursive resolver or synthetic relationship fallback. Native JSONL
replay accepts actual CLI lane dependency response files via the same optional
evidence root.

Package API detail loads pinned source-asserted dependents through
/packages/{packageId}/dependents. A reverse observation must contain an explicit
sourceTargetPackageId equal to the requested canonical ID, independently of
ownerReleaseId. Same-name records do not create a relationship. Role/cursor
remain pinned; retain unknown coverage/warnings and raw source metadata. No
resolution or install claim and no fixture fallback. Optional native JSONL
replay checks actual reverse responses; not a new HTTP/browser test.

API current view additionally loads declared source scopes at its exact pin.
Paged /sources retains opaque cursor; link to /sources/{sourceId} via a
pinned local UI query route. Exact coverage and provenance identity must
agree. Display distinct scopes even for same provider/registry, blocked and
unknown, counts/checkpoint/locator nullable. No global completeness claim.
The native JSONL replay validates actual source responses, not HTTP/browser.

API current view includes the publication history from /snapshots. History
is a server-observed parent chain, not ranked by time or version; page cursor
retains the selected snapshot. A history row links to ?mode=api&snapshot=ID,
which reads that pinned snapshot (not current), then uses the selected ID for
search/source pages. Invalid/unavailable pins never fall back. Browser navigation
and refresh clear old pending requests and cursors. Actual native response
replay uses CX_INDEX_SNAPSHOT_NATIVE_JSONL; no real socket/browser.
