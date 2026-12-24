# Route groups on the normal App

`RouteGroup` is a registration view borrowing an `App`. It combines API metadata
and calls the same `App::add` used for ungrouped routes. Normal dispatch,
request-scoped dependencies, errors, content codecs and OpenAPI generation all
use the final registered route.

```cpp
#include <cx/api.hpp>
#include <stdexcept>
#include <tuple>
#include <utility>

cx::api::App app;
cx::api::RouteGroupOptions options;
options.prefix = "/api";
options.operation_id_prefix = "api.";
options.tags = {"api"};
options.parameters = {cx::api::header<std::string>("X-Project").spec()};
auto api = cx::api::RouteGroup::create(app, std::move(options));
if (!api) throw std::runtime_error(api.error().detail);

cx::api::RouteGroupOptions child;
child.prefix = "/items";
child.operation_id_prefix = "items.";
child.tags = {"items"};
auto items = api->group(std::move(child));
if (!items) throw std::runtime_error(items.error().detail);

cx::api::RouteSpec spec;
spec.path = "/{id}";
spec.operation_id = "get";
auto added = cx::api::add_parameters(*items, std::move(spec),
    std::tuple{cx::api::path<int>("id")},
    [](const cx::api::RequestContext& context, int id) {
        cx::http::Response response;
        const auto value = std::string(*context.header("X-Project")) + ":" + std::to_string(id);
        for (char c : value) response.body.push_back(static_cast<std::byte>(c));
        return response;
    });
if (!added) throw std::runtime_error(added.error().detail);
// The App now owns GET /api/items/{id}, operation api.items.get.
```

Keep the borrowed App alive at the same address while using any group value.
Creating a group from a temporary App is deleted. Child groups own a snapshot
of their composed declarations and do not borrow their parent group. After
registration the group values may be destroyed; handlers and final metadata
are owned by the App as usual.

An empty prefix or `/` means the root. Other prefixes start with `/` and have no
trailing slash, empty segment, dot segment, query, fragment, backslash or raw
non-ASCII byte. A local route path also starts with `/`; local `/` maps to the
group root (`/api` for a group at `/api`, and `/` for a root group). There are no
implicit redirects or trailing-slash aliases. Use whole `{name}` segments for
path captures and the same ASCII identifier names accepted by CoreHTTP. Shared
path declarations can be supplied by a group, including a capture introduced by
a later local route; each final path must contain exactly its declared captures.

Operation ID prefixes concatenate verbatim, so include a separator such as `.`
when desired. A local operation ID is still required. Duplicate final operation
IDs, duplicate/ambiguous routes and route capacity errors come from the real
App/CoreHTTP registration and leave existing registered routes in place.

Tags inherit in parent, child and route order, with exact duplicates removed.
Parameter defaults inherit by `(location, name)`; HTTP header names compare
case-insensitively and other names compare exactly. A child or route declaration
replaces the entire matching default, including `required`, schema and
description. Duplicate declarations within one group or one route are errors.
Thus a route can explicitly make a shared header optional; two copies of the
same route-level header are not treated as an override. Shared declarations are
request metadata: the App enforces required presence, while the typed parameter
helper performs actual scalar decoding when used. They do not configure access
control or inject handler arguments by themselves.

`add_typed`, `add_form`, `add_parameters` and `add_multipart` accept a group as
their application argument. They keep their actual body and parameter codecs,
error responses and success metadata, then register through `group.add`.

For an App-only helper such as `add_async` or `add_negotiated`, use explicit
qualification once:

```cpp
auto qualified = items->qualify(local_spec);
if (!qualified) { /* report qualified.error().detail */ }
else {
    auto result = cx::api::add_async(items->app(), std::move(*qualified), handler);
    // Handle !result using the normal AppError path.
}
```

Pass a qualified spec to the underlying App/helper, not back to `group.add`, which
expects a local spec. Qualification alone does not register or reserve a route.
`openapi_document(app, info)` then emits only the actual fully qualified paths
and operation IDs. Existing App middleware, including explicit CORS middleware,
applies through the ordinary application pipeline; a group has no separate
middleware or router engine.

`tests/api_route_group.cpp` contains source tests using the in-process TestClient
for nesting, group lifetimes, root paths, shared/overridden declarations, real
metadata conflicts, typed JSON/form/parameter/multipart codecs, async handlers,
content negotiation and the final OpenAPI document. No build or execution is
implied by including those test sources.
