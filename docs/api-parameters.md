# Typed path, query, header and cookie parameters

cx/api/parameters.hpp binds scalar request parameters from the normal owning
RequestContext. It supports std::string, bool, standard integers up to 64 bits,
floating point and std::optional of one supported scalar. Returned strings and
tuples own their values and do not borrow parameter text from the context.

Individual handler code can call path_parameter<T>(context, name),
query_parameter<T>(context, name), header_parameter<T>(context, name) or
cookie_parameter<T>(context, name), receiving expected<T, ParameterError>.
The old already-decoded parse_parameter, path_parameter(name, value) and
query_parameter(Query, name) signatures remain available through typed.hpp.

For registration, descriptors share their runtime type with OpenAPI metadata:

~~~cpp
auto result = cx::api::add_parameters(app, std::move(route),
    std::tuple{
        cx::api::path<std::uint64_t>("item_id"),
        cx::api::query<std::optional<double>>("scale"),
        cx::api::header<std::optional<std::string>>("X-Locale"),
        cx::api::cookie<std::optional<bool>>("preview")},
    [](const cx::api::RequestContext& context, std::uint64_t id,
       std::optional<double> scale, std::optional<std::string> locale,
       std::optional<bool> preview) -> cx::http::Response {
        // Use values directly; generate a normal or owned streaming Response.
        return make_item_response(id, scale.value_or(1), locale.value_or("en"),
                                  preview.value_or(false));
    });
~~~

The callable accepts either (const RequestContext&, values...) or (values...).
RouteSpec and App::add remain the ordinary route/dispatch types. Matching
parameter metadata is replaced with the descriptor's scalar schema; an existing
description is preserved when the descriptor omits one. Other metadata remains.
Duplicate descriptors, including case aliases for one header, are rejected at
registration. The adapter supplies a documented 422 problem response, retaining
an explicit caller-supplied 422 description when already present.

Parameter<T>::read(context) and spec() also work independently.
bind_parameters(context, descriptors...) returns an owned tuple or a vector of
field errors in descriptor order. parameter_error_response converts errors to
the existing application/problem+json response. Input errors stop invocation;
handler exceptions become private 500 responses.

## Presence, repeats and decoding

A missing non-optional value is an error. A missing optional query/header/cookie
value is nullopt; empty present strings remain empty, and empty/malformed numbers
remain errors. Query ?flag without '=' is missing_value, including for an optional
type; it does not become true, empty text or nullopt. Path parameters are always
required, including a descriptor whose C++ value type is optional.

One scalar field must occur once. Repeated query keys, header fields or cookie
names are rejected even when the values match and even for optional types.
Header names use the existing case-insensitive Headers matching; query and cookie
names remain case sensitive. A comma inside one header is one scalar text value:
string retains it and a numeric parser rejects it. No array/list splitting or
first/last duplicate policy is silently selected.

The router provides a raw captured path segment. The context overload percent
decodes it once with the existing UTF-8 component decoder, preserves '+', and
rejects bad escapes, NUL and invalid UTF-8. Routing boundaries are selected before
that decoding. Query values already use App's query parser, including plus-as-space,
and are not decoded twice. Header and cookie values use their parsed text without
URL decoding. Raw-value parse_parameter and path_parameter(name, value) continue
to expect already-decoded text.

## Conversion and errors

Bool accepts exactly true or false. Integers use complete decimal conversion,
with destination-type bounds, no whitespace, leading '+' or trailing characters.
Floats use locale-independent general decimal conversion, require the complete
input and reject NaN, infinity, overflow and underflow. Scientific notation is
accepted. Optional changes presence handling, not lexical conversion.

ParameterError owns location, name, code, message and an optional conversion byte
offset in the decoded value. Typical codes are missing, missing_value, duplicate,
invalid_integer, invalid_boolean, invalid_number, non_finite, out_of_range and
invalid_encoding. The problem response names fields as location.name and includes
the offset in the message when available, without copying the submitted value.
App's existing required-presence check now uses the same location-qualified path
and distinguishes a bare query key from absence before the typed handler runs.
Malformed whole query/Cookie syntax still follows App's existing 400 boundary.

## OpenAPI metadata

The same Parameter<T> generates the scalar schema used by existing
openapi_document. Integer limits are exact signed/unsigned values; format is
int32 or int64 only when its domain fits. Full uint64 keeps exact min/max without
claiming a signed int64 format. Float/double use their number format and finite
range. Strings and booleans use their corresponding scalar type.

Optional query/header/cookie values set required=false while retaining the scalar
schema. They do not make a present wire value JSON null. Path metadata always
sets required=true. This follows the parameter presence model in the
[OpenAPI 3.1 Parameter Object](https://spec.openapis.org/oas/v3.1.0.html#parameter-object).
Arrays, deepObject/form objects and custom coercion are outside this first scalar
interface.

## Source integration

The implementation is header-only. typed.hpp includes parameters.hpp for its
existing public parameter helpers; App's context ownership and stream capture
remain in place. examples/cx-api-parameters/main.cpp uses all four locations and
the ordinary runner/docs path. tests/api_parameters.cpp uses real RequestContext,
App dispatch and openapi_document, covering ranges, optional/bare/duplicate rules,
single decoding, field problems, handler failure and emitted parameter schemas.

The new test needs the same runtime closure as existing api_app/api_openapi
tests. No additional production cpp or external dependency is required.
Implementation and unit/example sources were written without compiling, running
an App/server or executing tests.
