# Typed error context

`support/cx/core/error_context.hpp` adds a fixed-capacity wrapper without changing `cx::Error` or `cx::Result`:

```cpp
enum class ContextKey : std::uint8_t {
    operation, stage, byte_offset, item_index, limit, attempt
};
struct ContextEntry { ContextKey key; std::uint64_t value; };

template<class E, std::size_t Capacity = 4> class ErrorContext;
template<class E>
auto with_context(E&& error, ContextEntry entry)
    -> ErrorContext<std::remove_cvref_t<E>>;
```

Capacity is a compile-time bound from zero through 32. The wrapper owns its root error and a fixed array of numeric frames. `cause() const&` returns `const E&`; its rvalue overload is deleted. `frames() const&` returns `std::span<const ContextEntry>` and likewise cannot be called on an rvalue. `size()` reports stored frames and `truncated()` reports overflow. `push_context(entry) &` returns false and sets truncation when full; it leaves the root and existing frames intact. The factory stores its initial entry, so its default capacity is four.

When `E` has a const `code()` member, the wrapper's `code()` returns that value. `format_into(std::span<char>) const noexcept` emits the code (or `cx.context.unknown`), then frames such as ` [stage=2, byte_offset=17]`, and ` [truncated]` when needed. It writes only the available prefix, appends no NUL, and returns `{written, required}`. Decimal conversion is allocation-free; `required` saturates at `size_t` maximum.

Frames accept only the closed `ContextKey` enum and `uint64_t`; arbitrary strings, paths, input data, and secrets cannot be stored or formatted. The numeric values are still caller supplied: callers must avoid putting secret-derived values in them. Context labels and typed root errors can describe a failure without embedding payloads. For example, a typed decoder error can remain the root while frames record `stage=3` and `byte_offset=128`.

The header is standalone and includes its standard dependencies unless `CX_CORE_BUILDING_MODULE` is defined. A module unit defining that macro must provide: `<array>`, `<concepts>`, `<cstddef>`, `<cstdint>`, `<limits>`, `<span>`, `<string_view>`, `<type_traits>`, and `<utility>`. The integrating module should export this header's `cx` declarations as part of its module interface. No native wrapper is introduced.
