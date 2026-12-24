# HTTP `application/x-www-form-urlencoded` Implementation

> Status: Source uncompiled and untested.

## Overview

`support/cx/http/form.hpp` and `support/cx/http/form_impl.cpp` add an optional `application/x-www-form-urlencoded` wrapper layer in `cx::http` on top of the existing `cx::http::Query` parser and serializer.

## Design & Guarantees

1. **No duplicate parser/serializer**:
   - `Form` wraps `cx::http::Query` (`using FormEntry = QueryEntry;`) and delegates all field parsing, percent-encoding/decoding, UTF-8 validation, ordered repeats, and empty-string (`""`) vs absent (`std::nullopt`) value semantics to `Query`.
2. **Explicit form options (`FormOptions`)**:
   - `plus_as_space = true` (explicitly enabled for `application/x-www-form-urlencoded`).
   - `strip_leading_question_mark = false`.
   - `skip_empty_segments = true`.
   - `emit_utf8_charset = true` (emits `"application/x-www-form-urlencoded; charset=utf-8"`, or `"application/x-www-form-urlencoded"` when false).
   - `allow_extra_media_parameters = false`.
   - Resource limits enforced **before** parsing/encoding: `max_header_bytes` (4 KiB), `max_input_bytes` (64 KiB), `max_fields` (256), `max_decoded_bytes` (64 KiB), `max_output_bytes` (64 KiB).
3. **Strict `Content-Type` validation**:
   - Requires `application/x-www-form-urlencoded` (ASCII case-insensitive).
   - Optional `charset=utf-8` parameter (ASCII case-insensitive, supports RFC 9110 quoted-string unescaping, rejects duplicate `charset`, rejects non-UTF-8 charsets, and rejects unknown parameters unless `allow_extra_media_parameters = true`).
   - Rejects missing, duplicate, empty, oversized, or control-character-containing `Content-Type` headers.
4. **Owned inputs/outputs & typed `std::variant` errors**:
   - `Form` owns its underlying `Query` (`std::vector<QueryEntry>`), and encodes to owned `std::string`, `Text`, `std::vector<std::byte>`, or `EncodedFormBody`.
   - `FormError` is `std::variant<FormHeaderError, FormMediaError, FormSizeError, QueryError>`.
   - Rvalue reference/view accessors (`entries()`, `entry()`, `find_first()`, `first_value()`, `all_values()`) are deleted to match `Query` lifetime safety.
5. **Module macro guard**:
   - `support/cx/http/form.hpp` guards all `#include` directives under `#ifndef CX_HTTP_BUILDING_MODULE`.

## `Request` / `Response` Integration Note

`support/cx/http/exchange.hpp` defines `Request` and `Response` with `Headers headers` and `std::vector<std::byte> body`. Because `support/cx/http/headers.hpp` was not provided in context, `Form` does not guess `cx::http::Headers` lookup or mutation methods:

- `decode_form_request` reads `request.body` directly and accepts either `std::optional<std::string_view> content_type` or `std::span<const FormHeaderView> headers`.
- `encode_form_response` writes `response.body` only on success and returns the `Content-Type` header value (`std::string`) for the caller/parent integration layer to set on `response.headers`.
