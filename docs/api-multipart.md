# Bounded multipart routes

cx/api/multipart.hpp adds a normal App route adapter for multipart/form-data.
It calls existing parse_form_data on RequestContext::request and keeps the
parser's owning FormData. No boundary parser, uploaded-file path resolver or
storage operation is added.

~~~cpp
cx::api::MultipartInputOptions options;
options.parse.max_total_bytes = 2 * 1024 * 1024;
options.parse.max_file_bytes = 1024 * 1024;
auto result = cx::api::add_multipart(app, std::move(route),
    {cx::api::multipart_text("title"),
     cx::api::multipart_text("tag", false, true),
     cx::api::multipart_file("attachment")},
    [](const cx::api::RequestContext& context, cx::api::MultipartInput input) {
        auto title = input.text("title");
        auto tags = input.texts("tag");
        auto upload = input.file("attachment");
        return inspect_upload_response(*title, *tags, std::move(*upload));
    }, options);
~~~

The callable accepts (const RequestContext&, MultipartInput) or (MultipartInput)
and returns a normal HTTP Response. read_multipart(context, field_specs, options)
is also available for explicit handler composition. Input failures stop the
adapted callable; existing App exception/private-error behavior remains in place.

## Text and owned uploaded files

MultipartInput::text returns one owned UTF-8 string; texts returns an owned
string vector. Text decoding uses FormDataEntry's existing UTF-8/charset checks
and rejects NUL by default. Multipart strings are not URL decoded, so '+' and
percent signs remain ordinary text.

file returns one UploadedFile; files returns an owned vector. UploadedFile
retains field name, preferred filename, ASCII/extended filename metadata and
language, optional parsed Content-Type, part headers, original part index and
owned bytes. Those names are never interpreted as local paths, even when the
supplied metadata resembles one. Binary upload bytes are not UTF-8 decoded.
The caller chooses any later storage action explicitly.

field<T> reuses the existing scalar parameter parser for string, bool, integer,
float and optional text values. Optional means absence; invalid present text
remains an error. text_model<Model> extracts only decoded text entries into a
Query and calls the existing decode_form_model<Model> codec. It preserves that
codec's behavior: strings are not coerced to numbers, and multiple repeated
values become arrays while a single value stays scalar. Use texts for a stable
zero/one/many vector shape. Uploads are never inserted into model JSON.

## Fields, duplicates and limits

MultipartFieldSpec declares text or file, required presence, repeat allowance,
max_count and description. Scalar fields reject duplicates instead of choosing
the first/last value. Repeated fields retain input order and reject counts above
their declared budget. A text/file kind mismatch or missing required field is a
field error. Unknown names are rejected by default; an explicit
allow_unknown_fields permits additional scalar parts.

The existing FormDataOptions supply encoded-body, parts, distinct fields,
per-field values, files, per-field/file bytes, total payload and header budgets.
Those hard parser limits apply before semantic route checks. They remain active
for unknown or otherwise invalid fields. Request bytes have already passed the
HTTP server's existing body framing and decoded-body limits before dispatch.
This is bounded buffered multipart input, not incremental upload-to-disk I/O.

## Error responses and schema

Malformed boundaries/part syntax or duplicate/invalid Content-Type use 400.
Encoded/payload/header/part/file/count limits use 413. Missing or unsupported
media type and unsupported text charset use 415. Required, duplicate, unknown,
wrong-kind and invalid text fields use 422. Existing App's required empty-body
check remains its earlier 422 boundary. Parser and text-model causes remain
available in the returned error types.

multipart_error_response uses the existing problem response builder. It names
fields as form.name, retains a part index when available, and includes codes
without file contents or filename metadata. Invalid text in an error field name
falls back to a part/body path. Handler exceptions produce a private 500 response.

The same field specs build the RouteSpec multipart/form-data request schema:
text is string, file is binary string and repeated fields are arrays. Required
fields and array budgets are included. x-cx-max-bytes, x-cx-max-body-bytes,
x-cx-max-parts and x-cx-max-files record byte/aggregate budgets without pretending
they are character-length keywords. Existing success responses are preserved;
400/413/415/422 problem metadata is added when absent.

## Integration and unit source

The helper is header-only and depends on existing form_data_impl.cpp,
multipart_impl.cpp, media_impl.cpp, the form/query/model surfaces and normal
App/TestClient runtime. The common HTTP definitions distinguish FormDataEntry
from URL-encoded FormEntry and MultipartContentDisposition from the media class.

tests/api_multipart.cpp uses actual App/TestClient with fixed wire fixtures,
including explicit binary NUL/non-UTF-8 upload bytes. Cases cover owned values,
extended filename metadata, text/scalar/form-model codecs, repeated and wrong-kind
parts, 400/413/415/422 errors, limits, private handler failure and OpenAPI schema.
examples/cx-api-upload uses the ordinary runner and a browser multipart form.
The source, fixtures, compiler and test runner were not executed in this stage.
