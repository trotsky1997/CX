# HTTP Handler Mounting and VirtualHost Implementation

## Overview

`support/cx/http/mount.hpp` provides header-only HTTP `Handler` composition utilities in `namespace cx::http` using only the public types in `support/cx/http/exchange.hpp` (`Request`, `Response`, `Handler`, `Result`). It does not access `Router` internals or modify `support/cx/http/router.hpp`.

## Core Components

### 1. `mount(prefix, handler, options = {})`

Constructs an owned `Handler` (`Result<Handler, MountError>`) that mounts an inner `Handler` at an exact path-segment prefix:

- **Prefix validation (`MountError`)**:
  - `empty_prefix`: rejects `""`.
  - `non_root_prefix`: rejects prefixes not starting with `'/'`.
  - `malformed_prefix`: rejects control characters (`< 0x20`, `0x7F`), space (`0x20`), raw non-ASCII bytes (`>= 0x80`), `'?'`, `'#'`, `'\\'`, trailing `'/'` on non-root prefixes (e.g. `"/api/"`), empty segments (`"//"`), and dot segments (`"."`, `".."`).
  - `empty_handler`: rejects an empty `Handler`.
  - `limit`: enforces `MountOptions::max_prefix_bytes` (default `4096`) and `MountOptions::max_prefix_segments` (default `64`).
- **Segment-boundary matching and prefix stripping**:
  - Only root-anchored request targets (`target.front() == '/'`) can match.
  - For `prefix == "/"`, all root-anchored targets match and retain their path and query.
  - For `prefix != "/"`, `path` must equal `prefix` or have `'/'` immediately after `prefix` (`"/api"` matches `"/api"`, `"/api/"`, `"/api/users"`, `"/api?x=1"`, and does **not** match `"/api2"`).
  - Exact prefix matches map the forwarded path to `'/'` while preserving any `?query` suffix (`"/api?x=1"` -> `"/?x=1"`).
  - Non-matching requests return a `404 Not Found` `Response`.
- **Ownership and safety**:
  - Copies `prefix` into an owned `std::string` and moves `handler` into an immutable `std::shared_ptr` state shared across copies of the returned `Handler`.
  - Copies `Request` fields into a new owned `Request` with the stripped `target` before invoking the inner `Handler`.
  - Performs no percent-decoding, path canonicalization, or filesystem operations.

### 2. `MountTable`

Composes multiple `(prefix, Handler)` entries in a bounded table (`MountOptions::max_mounts`, default `256`):

- Rejects empty handlers, invalid prefixes, duplicate prefixes (`MountErrorCode::duplicate_prefix`), and capacity overflow (`MountErrorCode::limit`).
- Sorts prefixes by descending byte length (tie-breaking lexicographically) so the most specific segment-boundary prefix wins.
- `MountTable::handler()` snapshots the current entries into an owned `std::shared_ptr<const std::vector<...>>` so the returned `Handler` remains valid even if the `MountTable` is subsequently mutated or destroyed.
- Accepts any `cx::http::Handler`, including `Router::handler()`, nested `mount(...)` handlers, or per-route application handlers.

### 3. `VirtualHost`

Provides a bounded host-dispatch table (`VirtualHostOptions::max_hosts = 128`, `max_host_bytes = 253`, `strip_port = true`):

- Normalizes ASCII hostnames to lowercase and optionally validates/strips `:port` (supporting both `host:port` and bracketed IPv6 `[addr]:port`).
- Rejects empty/malformed/oversized/duplicate hosts and empty handlers with typed `VirtualHostError`.
- Supports an optional fallback `set_default(Handler)` and `dispatch(std::string_view host, const Request&)` (returns `400 Bad Request` on malformed host, `404 Not Found` when unmatched with no default).

## Limitations and Unverified Aspects

- **No automatic `Host` header extraction on `VirtualHost`**: `support/cx/http/headers.hpp` was not supplied in the workspace context, so `VirtualHost` accepts `std::string_view host` explicitly rather than guessing `Headers` lookup APIs.
- **Build/test status**: Source was authored without compilation or test execution (`uncompiled and untested`).
