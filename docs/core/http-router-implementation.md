# HTTP Router Implementation Notes

> Status: **Untested source**. This implementation was authored without compilation or test execution.

## Overview

`cx::http::Router` (`support/cx/http/router.hpp`, `support/cx/http/router_impl.cpp`) provides a synchronous request router layered on top of owned `cx::http::Request`, `cx::http::Response`, and `cx::http::Handler`.

## Routing Semantics

- **Methods**: Exact case-sensitive RFC 9110 HTTP token matching. `HEAD` matches only explicitly registered `HEAD` routes; there is no implicit fallback from `HEAD` to `GET`.
- **Paths**: Matches root-relative paths (`/`, `/users`, `/users/:id`) after stripping any `?query` suffix from `Request::target`. Non-root-relative targets or over-limit paths return `404 Not Found`.
- **Segments**: Supports literal segments and `:name` single-segment captures (`name` matches `[A-Za-z_][A-Za-z0-9_]*`). Captured segments must be non-empty. Wildcards, regular expressions, and percent-decoding are not implemented.
- **Precedence**: Matches via deterministic left-to-right segment trie lookup with backtracking, always preferring literal segments over `:param` edges regardless of route registration order.
- **404 vs 405**:
  - Unmatched path shape returns `404 Not Found`.
  - Matched path shape without the requested HTTP method returns `405 Method Not Allowed` with a sorted `Allow` header.

## Bounds & Validation

`RouterOptions` bounds:

- `max_routes` (default `256`)
- `max_path_bytes` (default `4096`)
- `max_path_segments` (default `64`)
- `max_params` (default `16`)

`Router::add` returns `Result<void, RouteError>` and rejects empty handlers, invalid HTTP method tokens, invalid paths (missing leading `/`, empty segments/`//`, trailing `/` except `/`, `?`/`#`/whitespace/control/non-ASCII bytes), invalid or duplicate `:name` parameters within a route, limit violations, duplicate routes, and ambiguous shapes (same method and segment shape with differing parameter names).

## Ownership & Security

- `Router::dispatch` is `const` and never mutates the `Router`.
- `RouteParams` (`std::map<std::string, std::string>`) is constructed per request and moved into the handler.
- Captured parameter values are untrusted raw path segments and never authorize or imply filesystem access.

## Usage

```cpp
#include <cx/http/router.hpp>

cx::http::Router router;
auto r1 = router.get("/users/me", [](const cx::http::Request&, cx::http::RouteParams) {
    cx::http::Response res;
    res.status = 200;
    return res;
});
auto r2 = router.get("/users/:id", [](const cx::http::Request&, cx::http::RouteParams params) {
    cx::http::Response res;
    const auto& id = params.at("id");
    (void)res.headers.set("X-User-Id", id);
    return res;
});

// Direct dispatch:
cx::http::Request req;
req.method = "GET";
req.target = "/users/42?verbose=1";
cx::http::Response resp = router.dispatch(req);

// Adapting to cx::http::Handler (e.g. for serve_one):
cx::http::Handler h = router.handler();
```
