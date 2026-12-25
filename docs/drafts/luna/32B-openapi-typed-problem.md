# 32B — Typed OpenAPI problem examples

This draft documents the reader-facing error contract currently present in
`cx-index/api/openapi.json`. It is a schema contract, not evidence of a live
HTTP implementation. `cx-index/api/README.md` says the SQLite reader, HTTP
failure handling, and runtime service remain implementation work.

## Positive examples

The reusable `components.schemas.Problem` object requires these five fields:

```json
{
  "type": "https://cx.example/problems/invalid-query",
  "title": "Invalid query",
  "status": 400,
  "code": "invalid_query",
  "detail": "cursor is not valid base64url"
}
```

An exact snapshot binding conflict uses the same typed shape and may carry the
optional concrete snapshot and field location:

```json
{
  "type": "https://cx.example/problems/cursor-conflict",
  "title": "Cursor does not match the request",
  "status": 409,
  "code": "cursor_snapshot_conflict",
  "detail": "cursor belongs to snapshot s1, not s2",
  "instance": "/api/v1/packages?cursor=opaque",
  "snapshotId": "s2",
  "coverage": null,
  "fieldPath": "cursor"
}
```

The documented response status set is exactly `400`, `404`, `409`, `410`,
`422`, `429`, and `503`. Route response schemas combine `Problem` with a
status constant. For example, `/packages` declares 400 for malformed input,
409 for cursor/snapshot binding conflicts, 422 for unsupported filter or
version semantics, 429 for a request budget exceeded (with `Retry-After`),
and 503 for selected published data being temporarily unavailable. A 404 is
only exact absence in known scope; unknown coverage is not absence. A 410
does not substitute the current snapshot.

## Negative controls

These are deliberately invalid against the checked-in schema:

* a problem missing `code`;
* `status: 500` (not in the declared public status enum);
* `status: "400"` (status is numeric);
* an extra `debugSql` member (`additionalProperties` is false);
* `snapshotId: 17` or an empty `fieldPath`.

The accompanying stdlib test loads the real OpenAPI file, follows the local
`#/components/schemas/Problem` reference, checks the required fields and
bounded/typed optional fields, and verifies the route-level status constants.
It prints normal `unittest` results when an executor later runs it. It does
not open a socket, invoke a CLI, or claim native/runtime behavior; the native
reader and public HTTP service are pending per the README.

Narrow source-ready command:

```text
python -m unittest tests/luna_32b_openapi_typed_problem.py -v
```

