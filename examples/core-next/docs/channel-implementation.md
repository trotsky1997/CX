# Bounded channel implementation

`support/cx/async/channel.hpp` provides an optional, synchronous bounded FIFO channel in `cx::async`. It uses owned shared state containing a mutex, `condition_variable_any`, and deque. It does not provide coroutines, an executor, or a runtime.

## API

- `enum class ChannelError { full, closed, cancelled, empty, zero_capacity }`.
- `enum class ReceiveStatus { value, empty, closed }` is declared for status-oriented integrations; the current `try_receive` represents empty as `unexpected(ChannelError::empty)` and drained/closed as a successful empty optional.
- `make_channel<T>(std::size_t capacity) -> Result<ChannelEndpoints<T>, ChannelError>` rejects zero capacity before allocating. `T` must be an unqualified object, nothrow move constructible, and nothrow destructible. Allocation exceptions follow the standard library/Core policy and are not translated to `ChannelError`.
- `ChannelEndpoints<T>` contains one `Sender<T> sender` and one `Receiver<T> receiver`.
- Both endpoint types are move-only and expose `clone()` to add a counted endpoint, plus idempotent `close()`.
- `Sender<T>::try_send(T&) -> Result<void, ChannelError>` rejects full/closed without moving from the argument. `send(T&, std::stop_token = {})` blocks until space, close, or cancellation; cancellation returns `cancelled` without moving the argument.
- `Receiver<T>::try_receive() -> Result<std::optional<T>, ChannelError>` returns `empty` while open and empty, an empty optional after all senders close and buffered items drain, and an item otherwise. `receive(std::stop_token = {}) -> std::optional<T>` blocks; nullopt means cancellation, receiver closure, or all senders closed and drained.

Dropping/closing the last sender preserves queued items and wakes receivers. Dropping/closing the last receiver discards queued items and wakes senders; item destructors run after releasing the mutex. Calls on separate cloned endpoint objects are safe concurrently. A single endpoint object should not itself be concurrently moved, closed, or invoked. Stop tokens are the standard `std::stop_token`; no native token bridge is required by this header.

## Module integration

The header includes `../core/result.hpp` unless `CX_ASYNC_BUILDING_MODULE` is defined. A future `cx.async` module interface must include these standard headers in its global module fragment before the header: `<condition_variable>`, `<cstddef>`, `<deque>`, `<memory>`, `<mutex>`, `<optional>`, `<stop_token>`, `<type_traits>`, and `<utility>`, and must make the Core `Result` declarations available. No native wrappers or platform headers are used.
