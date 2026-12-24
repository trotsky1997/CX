# Typed request parameters

This example registers GET /items/{item_id} through add_parameters and the real
App/RequestContext path. One tuple describes both runtime scalar values and
OpenAPI parameters. item_id is uint64, q is optional string, detailed is optional
bool, scale is optional double, X-Locale is an optional header and theme is an
optional cookie. Application defaults are selected explicitly in the handler.

The ordinary runner binds loopback by default. A request such as
/items/42?q=hello+world&detailed=true&scale=1.25 with X-Locale: en and
Cookie: theme=dark reaches the handler as owned typed values. Duplicate scalar
fields, malformed numbers, non-finite floats or missing required fields return
field errors in a 422 problem response without invoking the handler.

The registered /openapi.json and documentation page use the same descriptor
schemas. --openapi emits the route document through the existing runner without
starting the service. Other runner flags retain their existing behavior.

Only source is supplied here; no service, example or test runner was executed.
