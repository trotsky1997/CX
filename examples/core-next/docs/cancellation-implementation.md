# CX Core 18.6 Cancellation Primitives

This increment adds optional synchronous cancellation values in
[`cx::async`](../../support/cx/async/cancel.hpp). It has no event loop, timer
thread, native calls, or automatic interruption. Callers and adapters decide
when to inspect cancellation state.

## API

- `enum class StopReason { requested, timeout, parent }`.
- `StopSource()` owns a standard `std::stop_source` in shared state.
  `token() const noexcept -> StopToken` returns an owning view, and
  `request_stop(StopReason = StopReason::requested) -> bool` records the first
  reason and requests stop. It returns true only for the first request.
- `StopToken()` is inert. `stop_requested() const noexcept -> bool`,
  `stop_possible() const noexcept -> bool`,
  `reason() const -> std::optional<StopReason>`, and
  `native_token() const noexcept -> std::stop_token` expose read-only state.
  The native token supports standard stop-aware adapters and callbacks.
- `Deadline` stores either no time or a `std::chrono::steady_clock` time point.
  `none()`, `at(time_point)`, and templated `after(duration)` construct values;
  `has_value()`, `expired()`, and `remaining()` inspect them. A missing deadline
  yields `nullopt` from `remaining()`; an expired deadline yields zero. Negative
  and zero durations mean “now”; durations that exceed the representable clock
  range clamp to `time_point::max()`.
- `Cancellation { StopToken token; Deadline deadline; }` combines both inputs
  for adapters.

## Lifetime and allocation

Sources and tokens share the state through `std::shared_ptr`; tokens remain
valid after their source object is destroyed. Default tokens hold no state.
Constructing a source may allocate and follows the standard allocator's
behavior, including its allocation-failure behavior. A stop reason is protected
by a mutex and set before `std::stop_source::request_stop()` runs callbacks, so
callbacks can read the first reason. Callbacks execute synchronously on the
requesting thread according to the standard stop-token contract; callbacks
should avoid blocking or throwing. `reason()` may wait briefly for a concurrent
request. Repeated requests do not replace the first reason.

The header's direct standard-library includes are `<chrono>`, `<memory>`,
`<mutex>`, `<optional>`, `<stop_token>`, and `<utility>`. A module interface
including this header must define `CX_ASYNC_BUILDING_MODULE` and provide those
standard-library declarations in its global module fragment. There are no
native wrappers or module/export-manifest edits in this increment.

## Example

[`examples/core-cancellation/main.cpp`](../../examples/core-cancellation/main.cpp)
shows a worker adapter checking a token and deadline between synchronous steps.
