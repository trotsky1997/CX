# HTTP Middleware Implementation

## Overview

`support/cx/http/middleware.hpp` provides header-only, synchronous, lifetime-safe middleware composition in `namespace cx::http` over `cx::http::Request`, `cx::http::Response`, and `cx::http::Handler` from `support/cx/http/exchange.hpp`.

The header guards its `#include` directives with `#ifndef CX_HTTP_BUILDING_MODULE`, introduces no OS-specific dependencies, maintains no global state, and performs no hidden server launches or network I/O.

## Public API Surface

- `cx::http::Middleware`: `std::function<Response(const Request&, const Handler&)>`
- `cx::http::PipelineOptions`: `{ std::size_t max_middlewares = 64; }`
- `cx::http::Pipeline`: bounded middleware builder with:
  - `add(Middleware)` / `use(Middleware)` returning `Result<void, MiddlewareError>`
  - `handler(Handler)` returning `Result<Handler, MiddlewareError>`
  - `size()`, `capacity()`, `empty()`, `clear()`
- `cx::http::compose(std::vector<Middleware>, Handler, PipelineOptions = {})`: convenience helper delegating to `Pipeline`.
- Built-in adapters (returning `Result<Middleware, MiddlewareError>`):
  - `response_header(std::string name, std::string value, HeaderMode mode = HeaderMode::set)`
  - `request_hook(RequestHook)` (`std::function<void(Request&)>`)
  - `observe_request(RequestObserver)` (`std::function<void(const Request&)>`)
  - `response_hook(ResponseHook)` (`std::function<void(Response&)>`)
  - `response_hook_with_request(ResponseWithRequestHook)` (`std::function<void(const Request&, Response&)>`)
  - `request_response_hook(RequestHook, ResponseHook)`

## Ownership and Lifetime Model

`Pipeline::handler(final_handler)` snapshots the registered `std::vector<Middleware>` and `final_handler` into an immutable `std::shared_ptr<const detail::ChainState>` owned by `detail::StepHandler`. The returned `Handler`:

- Does not borrow `this` or any caller-owned `std::vector`.
- Remains valid if the `Pipeline` is cleared, modified, moved, or destroyed.
- Is copyable and safe to copy, sharing the immutable `ChainState`.
- Keeps `ChainState` alive even if a middleware copies `next`.

## Execution Order and `next` Semantics

Middlewares execute synchronously in deterministic FIFO registration order (`0` -> `1` -> ... -> `final_handler`), unwinding responses in reverse order.

- Built-in adapters invoke `next` at most once (exactly once on the non-throwing path).
- **Limitation on user-supplied multiple `next` calls**: Because `Middleware` takes `const Handler& next` where `Handler` is `std::function<Response(const Request&)>`, `next` is copyable and re-callable. The type system does not enforce single-shot invocation of `next`. If user middleware invokes `next` multiple times, all downstream middlewares and `final_handler` will execute once per call (with safe `ChainState` lifetime, but repeated side effects and work). Conversely, returning without calling `next` short-circuits downstream middlewares and `final_handler`.

## Errors and Exceptions

- Construction and registration errors use `Result<..., MiddlewareError>` with codes `empty_middleware`, `empty_handler`, `empty_hook`, `invalid_header`, and `capacity_exceeded`.
- `response_header` validates HTTP field-name token syntax and rejects CR/LF/NUL/CTL characters in field values at construction time without recording raw header values in `MiddlewareError`.
- Exceptions thrown by allocation (`std::bad_alloc`), user middlewares, hooks, or `final_handler` propagate directly to the caller of the composed `Handler` (compatible with `serve_one` handler error handling).
- If the underlying `Headers` mutation method returns a `Result`-like object whose `has_value()` is false during `response_header`, `std::runtime_error` is thrown.

## Scope Boundaries

No authentication, cryptography, cookie, cache, CORS, or security policy is invented or bundled. `apply_header` dispatches via C++23 `requires`-constrained `if constexpr` branches against `cx::http::Headers` (`set`, `insert_or_assign`, `operator[]`, `add`, `append`, or container entries).
