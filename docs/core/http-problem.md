# HTTP Problem Details (`cx::http::Problem`)

`support/cx/http/problem.hpp` provides an owned, RFC 9457-style Problem Details model, a bounded zero-dependency JSON serializer, and an HTTP `Response` builder in `cx::http`.

## Data Model

- `Problem`: owned struct with `{type, title, status, detail, instance, errors}`.
  - `type` defaults to `"about:blank"`.
  - `status` defaults to `500`.
  - `errors` is a `std::vector<ProblemFieldError>` where each entry owns `{path, code, message}`.
- `kProblemMediaType`: `"application/problem+json"`.

## Explicit Data & Security Contract

- **Explicit caller data only**: `Problem`, `ProblemBuilder`, `serialize_problem_json`, and `build_problem_response` never read or auto-copy `std::exception::what()`, raw request/response payloads, or secret/credential values.
- **No extra JSON runtime dependency**: Serialization uses an internal bounded RFC 8259 JSON writer in `support/cx/http/problem_impl.cpp` so base `cx::http` does not depend on external JSON parsers or `nlohmann::json`.

## Validation, Bounds, and Typed Errors

`serialize_problem_json` and `build_problem_response` return `Result<..., ProblemError>` with:

- `ProblemErrorCode::invalid_status`: `status` is outside `100..599` (for JSON) or outside body-allowed HTTP statuses (`200..599` excluding `204` and `304`) when building a `Response`, or `< 400` when `require_error_status` is enabled.
- `ProblemErrorCode::invalid_utf8`: any string member (`type`, `title`, `detail`, `instance`, or `errors[i].{path, code, message}`) or `reason` contains ill-formed UTF-8 (including overlong encodings and UTF-16 surrogates).
- `ProblemErrorCode::too_many_errors`: `problem.errors.size()` exceeds `ProblemSerializeOptions::max_errors` (default `64`).
- `ProblemErrorCode::output_too_large`: serialized JSON exceeds `ProblemSerializeOptions::max_bytes` (default `65536`), or an individual field exceeds `max_field_bytes` when non-zero.
- `ProblemErrorCode::invalid_header_input`: invalid HTTP `version`, invalid `reason` characters, or reserved framing headers (`Content-Type`, `Content-Length`, `Transfer-Encoding`) supplied in `extra_headers`.
- `ProblemErrorCode::header_error`: `Headers::append` or `Headers::set` failed; `ProblemError::header_error` preserves the underlying `HeaderError`.

`build_problem_response` always sets:
- `Content-Type: application/problem+json`
- `Content-Length` equal to the exact byte length of `Response::body`.

## Explicit Model Error Adapters

`problem.hpp` does not assume or invent fields of external validation types. Callers convert their own model/validation error ranges explicitly:

- `adapt_model_errors(source, convert)` -> `std::vector<ProblemFieldError>`
- `append_model_errors(problem, source, convert)`
- `append_model_errors_bounded(problem, source, convert, max_errors)` -> `Result<void, ProblemError>`
- `ProblemBuilder::add_errors(source, convert)`

## Usage

```cpp
#include <cx/http/problem.hpp>

auto res = cx::http::ProblemBuilder(422, "Validation Failed", "https://example.invalid/probs/validation")
    .detail("Request body fields failed validation.")
    .instance("/v1/orders")
    .add_error("items[0].quantity", "min_value", "Quantity must be at least 1.")
    .header("Cache-Control", "no-store")
    .build_response();
```

To adapt an existing domain error collection explicitly:

```cpp
cx::http::Problem problem;
problem.status = 400;
problem.title = "Invalid Input";

auto adapted = cx::http::append_model_errors_bounded(
    problem,
    domain_errors,
    [](const auto& err) {
        return cx::http::ProblemFieldError{err.field_path, err.rule_code, err.summary};
    },
    32);
```
