# Explicit CORS middleware

`cx::api::cors` returns an owning CoreHTTP middleware for the normal `App::use`
pipeline. The default `App` is unchanged. Installing `cors()` with no options
grants no cross-origin access. A minimal policy is:

```cpp
#include <cx/api.hpp>
#include <utility>

cx::api::App app;
cx::api::CorsOptions options;
options.resource_origin = "https://api.example";
options.allowed_origins = {"https://ui.example"};
options.allowed_methods = {"GET", "POST"};
options.allowed_headers = {"Content-Type", "Authorization"};
options.expose_headers = {"X-Request-Id"};
options.allow_credentials = true;
options.max_age_seconds = 300;
options.rejected_requests = cx::api::CorsRejection::forbidden;
auto middleware = cx::api::cors(std::move(options));
if (!middleware) { /* report middleware.error().field and .detail */ }
else if (!app.use(std::move(*middleware))) { /* report pipeline error */ }
```

Register CORS before other middleware whose returned responses need the same
policy. It decorates ordinary downstream responses, including routed errors,
without replacing their status, body or stream. It owns all response
`Access-Control-*` fields: fields returned by downstream handlers are removed
before the configured grants are applied. This also prevents a handler from
adding a grant to a response denied by this middleware.

Origin lists contain explicit HTTP(S) origins with no path, trailing slash,
userinfo, query or fragment. Parsing uses CoreHTTP's ASCII HTTP(S) authority
parser, including bracketed IPv6 and ports 1–65535. Scheme/host case and default
ports are normalized for comparison; an approved request origin is emitted as
received after outer optional whitespace is removed. Hostnames must be ASCII
(use an already serialized IDN/punycode name). Origins are never resolved or
fetched. Under an explicit origin-list policy, opaque origin `null` requires its
own `allowed_origins` entry; an explicit any-origin policy includes it. It cannot
be used for `resource_origin`. Different opaque origins all serialize
as `null`, so that entry is a deliberate grant to that entire category.

`resource_origin` is a trusted application setting. It lets a same-origin
request carrying `Origin`, such as a POST, follow its usual route even if the
method is not granted to cross-origin callers. The middleware does not infer the
service origin from `Host`, `Forwarded` or proxy fields. Configure the external
origin appropriate to the deployment. Without this setting, requests carrying
Origin are evaluated against the explicit cross-origin policy.

Methods are case-sensitive HTTP tokens. Request-header and exposed-header names
are case-insensitive and deduplicated. No method or request-header permission is
added implicitly. `Authorization` therefore needs its own allowlist entry.
For a public non-credentialed policy, explicitly set `allow_any_origin = true`;
this emits `Access-Control-Allow-Origin: *`. Combining it with credentials or a
separate origin list is a configuration error. Wildcards in methods, request
header names and exposed header names are not supported.

An OPTIONS request with both `Origin` and `Access-Control-Request-Method` is
handled as preflight. The middleware checks the origin, the requested method and
every requested header. An approved preflight returns 204, the approved method
and headers, and optional credentials/max-age fields without calling the
application route. A denied preflight returns 403; malformed or duplicate origin
or requested-method fields return 400. Both responses omit CORS grants. OPTIONS
without either defining field remains an ordinary application request. These
response/header semantics follow the [Fetch CORS protocol](https://fetch.spec.whatwg.org/#http-cors-protocol).

For ordinary denied cross-origin requests, `CorsRejection::omit_headers` (the
default) calls the application and returns its response with CORS grants removed.
`CorsRejection::forbidden` returns 403 before the application handler. CORS
controls browser response sharing; application authentication and permission
checks still belong in the route or access middleware.

The middleware merges all existing `Vary` fields case-insensitively and adds
`Origin`; preflight also adds `Access-Control-Request-Method` and
`Access-Control-Request-Headers`. Existing `Vary: *` is preserved. An invalid
downstream Vary value or insufficient response-header capacity produces a fresh
500 response with no partial CORS grant.

`examples/cx-api/cors.cpp` is a separate real application entry point using the
normal API runner. `tests/api_cors.cpp` contains in-process TestClient cases for
ordinary and preflight traffic, credentials, explicit rejections, same-origin
requests, default denial, Vary merging, streams, malformed fields and response
header capacity failures. These are source examples; no compilation or execution
is implied by their inclusion.

普通 CX 原生使用入口为 cx run -p cx-api-cors-example。应用端服务配置由该包的 [native.api] 提供。
