# CX Core 18.3 Increment: Inline Single-Threaded FIFO `cx::Ring<T, N>`

[CX Core Design Proposal](../core.md) · [Values, Errors and Memory](values.md) · [StaticVec Record](static-vec-implementation.md)

**Current source-package status:** `cx::Ring` and its error enum are included in `cxcore@0.5.0`, the canonical umbrella and `import cx.core`, together with the overloaded `cx::error_code`. The [core-collections example](../../examples/core-collections/README.md) uses scoped checked borrows before mutation in the six-flag C++29 Strict profile. This is source-package delivery, not a newly released SDK or completion of all collection capabilities.

**Initial candidate record (historical):** Focused C++23 source increment on branch `agy-neon-ring` (base `182eef9`). Implements `cx::Ring<T, N>` and `cx::RingError` in [ring.hpp](../../support/cx/core/ring.hpp) without modifying existing headers (`static_vec.hpp`, `result.hpp`, `core.hpp`, etc.), `cx-index/`, or `tools/sync_cxcore.py`. Package/module wiring is left to the coordinator. Does **not** claim concurrency/atomics, contiguous `std::span<T>` storage, freestanding support, or Formal proofs.

## Storage & Concurrency Model

`cx::Ring<T, N>` is a fixed-capacity, single-threaded FIFO queue backed by inline `std::array<std::optional<T>, N>` plus `head_` and `size_` cursors.
- Allocates **zero** container storage and manages **zero** raw uninitialized memory manually (`T` itself may allocate).
- Not contiguous `std::span<T>` storage and **not** thread-safe / atomic / lock-free (concurrent producers/consumers require external synchronization or a channel).
- Requires non-cv object `T` with `std::is_nothrow_destructible_v<T>`.
- `N == 0` is guarded at compile time (`if constexpr (N == 0)`) so modulo-0 or zero-size array indexing is never instantiated.
- Wrapped slot indices are computed via `tail_space = N - head_; offset < tail_space ? head_ + offset : offset - tail_space` without adding `head_ + offset` across `N` or dividing by `N`.

## Public API (`support/cx/core/ring.hpp`)

| Symbol / Member | Signature & Contract |
| --- | --- |
| `cx::RingError` | `enum class RingError : std::uint8_t { full, empty };` with `cx::error_code(RingError) -> std::string_view` (`"cx.core.full"`, `"cx.core.empty"`). Preserves `cx::Error`, `cx::Result`, and `cx::StaticVecError` ABI unchanged. |
| Constructors & assignment | Default empty `constexpr Ring() noexcept = default`; `~Ring() noexcept = default`. Copy/move constructors are defaulted and constrained on `std::copy_constructible<T>` / `std::move_constructible<T>` (standard partial-object cleanup destroys already-constructed slots on throw). Copy/move assignment use self-safe explicit FIFO reconstruction (`clear()` then `emplace` active source elements via `other.slot_index(i)`, incrementing `size_` only after each `emplace` succeeds), requiring only `std::copy_constructible<T>` / `std::move_constructible<T>`. |
| `size()`, `capacity()`, `empty()` | `constexpr ... noexcept`. |
| `try_push(U &&)` | `[[nodiscard]] Result<void, RingError> try_push(U &&value) noexcept(std::is_nothrow_constructible_v<T, U &&>)`. Checks `size_ >= N` **before** forwarding/moving `value` so full rejection leaves the caller's source untouched; increments `size_` only after `emplace` succeeds. |
| `try_pop()` | `[[nodiscard]] std::optional<T> try_pop() noexcept requires std::is_nothrow_move_constructible_v<T>`. Pops and returns the oldest (front) element in FIFO order, resetting its slot and advancing `head_`; returns `std::nullopt` when empty. Constrained to nothrow move construction so removing an element cannot lose it to an exception. |
| `clear()` | `void clear() noexcept`. Resets active slots in FIFO order and resets `head_ = 0`, `size_ = 0`. |
| `try_front()` | `[[nodiscard]] Result<std::reference_wrapper<T>, RingError> try_front() & noexcept` and `const &` overload returning `reference_wrapper<const T>`; `&&` and `const &&` overloads are `= delete`. |

## Exception Guarantees, Lifetimes, and Checker Notes

- **Copy/move assignment basic guarantee (no strong rollback):**
  - Self-assignment (`this == &other`) is a no-op.
  - For distinct objects, old target elements are destroyed by `clear()` first (`head_ = 0`, `size_ = 0`), then active source elements are emplaced in FIFO order (`slots_[0]`, `slots_[1]`, ...) with `++size_` only after each `emplace` succeeds.
  - If constructing element `k` throws (`noexcept(is_nothrow_copy_constructible_v<T>)` / `noexcept(is_nothrow_move_constructible_v<T>)`), old target elements have already been discarded, target holds the valid constructed FIFO prefix `[0 .. k - 1]` with `size() == k` and **zero engaged slots outside `size_`**, and `clear()` / `~Ring()` destroys every remaining target-owned element.
  - Moved-from source rings retain their active slots with `T`'s normal moved-from state (not promised empty), while keeping valid `head_`/`size_` invariants.
  - `Ring` makes no promise about external side effects performed by arbitrary throwing `T` constructors or argument expressions.
- **Borrow invalidation & Strict mode:** References from `try_front()` borrow `slots_[head_]` and are invalidated by `try_pop()`, `clear()`, assignment, move, or destruction. Under CXC Strict (`-fcx-safety=strict`), consumed owners (`std::move`) must be reinitialized before reading (`CX2002`).
- **Diagnosed CXC Strict limitation (preserved, not masked):** For owning element types (`int`, `std::string`, `std::unique_ptr<int>`), `Ring::try_pop()` passes Strict cleanly. For a borrow-carrying element type `T` holding `std::reference_wrapper<U>`, CXC Strict conservatively treats `std::optional<T> out(std::in_place, std::move(*slot))` as borrowing `slot` and flags `slot.reset()` with `CX2001`/`CX2003` (minimal fixture retained at [build/ring/strict_pop_borrow_type_limit.cpp](../../build/ring/strict_pop_borrow_type_limit.cpp)).

## Runnable Example

```cpp
#include <iostream>
#include <cx/core/ring.hpp>

int main() {
    cx::Ring<int, 2> q;
    if (!q.try_push(10) || !q.try_push(20)) return 1;
    if (auto first = q.try_pop()) {
        if (!q.try_push(30)) return 2; // wraps around
        if (auto front = q.try_front()) {
            std::cout << "popped=" << *first << " next=" << front->get() << '\n';
        }
    }
    return 0;
}
```

## Verification Summary (`build/ring`)

Retained evidence in [build/ring/evidence.json](../../build/ring/evidence.json) (private CXC `3a74ba2a...`, ordinary `-I support`, `-Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion -Werror`, zero unsafe grants):
- Ordinary C++23: `rc=0`, `PASS core_ring checks=84` (FIFO + multi-cycle wraparound, `try_front` mutable/const borrow, full rejection preserving move source, move-only wraparound + move-assign, wrapped pop/clear/destructor counts, `N == 0`, and wrapped throwing-copy / throwing-move assignment confirming zero hidden live slots).
- Strict C++23 (`-fcx-safety=strict -DCX_RING_STRICT_TEST`): `rc=0`, `PASS core_ring checks=50` (zero warnings, zero unsafe blocks).
- Compile-only negatives (`-fsyntax-only`): `neg_rvalue_try_front` (deleted `try_front() &&`) and `neg_copy_moveonly_ring` (copy disabled for move-only `T`) both rejected (`rc=1`).
- Preserved Strict limitation fixture: `strict_limit_pop_borrow_carrier` (`CX2001`/`CX2003` on popping `std::reference_wrapper`-carrying `T`).
