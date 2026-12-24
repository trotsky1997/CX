# HTTP Model Bridge Implementation Notes

## Overview

`support/cx/http/model.hpp` is an optional header-only template bridge in `namespace cx::http` connecting HTTP `Request`/`Response` values from `<cx/http/exchange.hpp>` with `<cx/core/model.hpp>`. It stays separate from the base `cx/http.hpp` umbrella and introduces no runtime or JSON engine dependency.

## Public API (`cx::http`)

- `JsonOptions`: Configures `max_bytes` (default `1 MiB`) and forwards `cx::model::options`.
- `JsonErrorCode` / `JsonOperation` / `JsonError`: Variant-backed error type (`JsonMediaTypeError`, `JsonSizeError`, `HeaderError`, `cx::model::validation_error`) with `kind()`, `operation_id()`, `domain()`, `code()`, `operation()`, `message()`, and typed accessors (`media_type_error()`, `size_error()`, `header_error()`, `validation_error()`).
- `decode_json<Model>(const Request&, JsonOptions = {}) -> Result<Model, JsonError>`:
  1. Requires a single `Content-Type` header matching `application/json` (case-insensitive) with an optional `charset=utf-8` parameter (unquoted or quoted, case-insensitive).
  2. Bounds `request.body.size()` against `options.max_bytes` before parsing.
  3. Invokes `cx::model::validate_json<Model>` and preserves any `cx::model::validation_error` (including model UTF-8 validation errors) by value.
- `json_response<Model>(const Model&, unsigned status = 200, JsonOptions = {}) -> Result<Response, JsonError>`:
  1. Serializes via `cx::model::dump_json<Model>` with `options.max_bytes`.
  2. Sets `Content-Type: application/json; charset=utf-8` and `Content-Length` matching the owned `Response::body` byte vector, surfacing `HeaderError` separately on header insertion failure.

## Module & Status Notes

- Respects `CX_HTTP_BUILDING_MODULE` around `#include` directives for optional `cx.http.model` module integration by the parent build.
- Diagnostic messages never echo raw request or response payloads.
- **Untested source**: Authored statically against supplied headers and signatures; not compiled or tested.
