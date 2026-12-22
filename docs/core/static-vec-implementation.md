# CX Core 18.3 Increment: Inline-Storage `cx::StaticVec<T, N>`

[CX Core Design Proposal](../core.md) · [Values, Errors and Memory](values.md) · [Bounded Integers](bounded-implementation.md)

**Current source-package status:** `cx::StaticVec` and its error enum are included in `cxcore@0.5.0`, the canonical umbrella and `import cx.core`, together with the overloaded `cx::error_code`. The [core-collections example](../../examples/core-collections/README.md) uses scoped checked borrows before mutation in the six-flag C++29 Strict profile. This is source-package delivery, not a newly released SDK or completion of all collection capabilities.

**Initial candidate record (historical):** Focused C++23 source increment on branch `agy-neon-static-vec` (base `521f7dc`). Implements `cx::StaticVec<T, N>` and `cx::StaticVecError` in [static_vec.hpp](../../support/cx/core/static_vec.hpp) without modifying existing Core headers, `stream.hpp`, `core.hpp`, `cx-index/`, or `tools/sync_cxcore.py`. Package/module wiring is left to the coordinator. Does **not** claim contiguous `std::span<T>` storage, layout-optimized union storage, freestanding support, or Formal proofs.

## Storage Model & Representation

`cx::StaticVec<T, N>` stores elements inline in `std::array<std::optional<T>, N>` plus `std::size_t size_`.
- The container itself allocates **zero** heap memory and performs **zero** manual raw-memory lifetime management (no placement `new`, `std::launder`, or `reinterpret_cast`).
- Because each slot is a `std::optional<T>`, elements are **not** contiguous `T` storage (no `data()` / `std::span<T>` view).
- Elements `T` themselves may still allocate (e.g., `std::string`, `std::unique_ptr<int>`).
- `T` must be a non-cv object type with a non-throwing destructor (`std::is_nothrow_destructible_v<T>`). `N == 0` is fully supported.

## Public API (`support/cx/core/static_vec.hpp`)

| Symbol / Member | Signature & Contract |
| --- | --- |
| `cx::StaticVecError` | `enum class StaticVecError : std::uint8_t { full, out_of_range };` with `cx::error_code(StaticVecError) -> std::string_view` (`"cx.core.full"`, `"cx.core.out_of_range"`). Does not modify `cx::Error` or `cx::Result`. |
| Constructors & assignment | Default empty `constexpr StaticVec() noexcept = default`; `~StaticVec() noexcept = default`. Copy/move constructors are defaulted and constrained on `std::copy_constructible<T>` / `std::move_constructible<T>` (standard partial-object cleanup destroys constructed slots on throw). Copy/move assignment use self-safe explicit slot-by-slot reconstruction (`clear()` then `emplace` active source slots, incrementing `size_` only after each `emplace` succeeds), requiring only `std::copy_constructible<T>` / `std::move_constructible<T>` (not `copy_assignable` / `move_assignable`). A moved-from `StaticVec` retains its active slots with normal moved-from `T` semantics and is **not** promised empty. |
| `size()`, `capacity()`, `empty()` | `constexpr ... noexcept`. |
| `try_push(U &&)` | `[[nodiscard]] Result<void, StaticVecError> try_push(U &&value) noexcept(std::is_nothrow_constructible_v<T, U &&>)`. Checks `size_ >= N` **before** forwarding/moving `value`, so full rejection (`StaticVecError::full`) preserves the caller's source untouched. Increments `size_` only **after** `slots_[size_].emplace(...)` succeeds, so a constructor exception preserves the container shape. Any effects that T itself performs on an aliased argument still follow T's contract. |
| `try_pop()` | `[[nodiscard]] std::optional<T> try_pop() noexcept requires std::is_nothrow_move_constructible_v<T>`. Returns `std::nullopt` when empty (including `N == 0`); otherwise moves out the last element, resets its slot, and decrements `size_`. Constrained to nothrow-move `T` so removing an element cannot lose it to an exception. |
| `clear()` | `void clear() noexcept`. Resets active slots in reverse LIFO order and sets `size_ = 0`. |
| `try_at(std::size_t)` | `[[nodiscard]] Result<std::reference_wrapper<T>, StaticVecError> try_at(std::size_t) & noexcept` and `const &` overload returning `reference_wrapper<const T>`. `&&` and `const &&` overloads are `= delete`. No unchecked public `operator[]`. |

## Exception, Lifetime, and Ordinary vs. Strict Notes

- **Operations that may throw due to `T` and exact exception guarantees:**
  - `try_push(U &&)`: propagates any exception thrown while constructing `T` from `U &&` (`noexcept(std::is_nothrow_constructible_v<T, U &&>)`). Never throws on full rejection; container shape (`size_` and existing elements) is preserved if construction throws.
  - Copy construction / move construction: defaulted (`noexcept(std::is_nothrow_move_constructible_v<T>)` for move). If element `k` throws during construction, C++ destroys slots `k - 1 .. 0` automatically and no `StaticVec` object is formed.
  - Copy assignment (`noexcept(std::is_nothrow_copy_constructible_v<T>)`) and move assignment (`noexcept(std::is_nothrow_move_constructible_v<T>)`): **basic exception guarantee** (no strong rollback). Self-assignment (`this == &other`) is a no-op. For distinct objects, the old target elements are destroyed by `clear()` first, then each active source element is emplaced and `size_` is incremented only after `emplace` succeeds. If element `k` throws, the old target is already discarded, target retains the valid constructed prefix `[0 .. k - 1]` (`size() == k`), **no slot at or beyond `size_` is engaged**, and subsequent `clear()` or destruction destroys every remaining target-owned element. Source moved-from slots remain engaged with normal moved-from `T` state.
  - Default construction, destruction, `size()`, `capacity()`, `empty()`, `try_pop()`, `clear()`, and `try_at()` are all `noexcept`.
- **Per-slot lifetime & borrow invalidation:** References returned by `try_at(i)` borrow `slots_[i]`. They are invalidated when slot `i` is removed by `try_pop()` or `clear()`, overwritten by container assignment, moved from, or when the `StaticVec` is destroyed. Because storage is fixed inline (no reallocation), pushing into a *higher* slot `j > i` does not reallocate slot `i`, though under CXC Strict a mutable operation on the container still ends prior live borrows of the container.
- **Ordinary vs. Strict differences:**
  - Under ordinary C++23, callers may inspect a source object after a rejected `v.try_push(std::move(src))` (because `try_push` returns `StaticVecError::full` before moving `src`).
  - Under CXC Strict (`-fcx-safety=strict`), evaluating `std::move(src)` marks `src` as consumed at the call site regardless of runtime branch outcome, so callers must reinitialize `src` before reading it again (avoiding `[CX2002]`).

## Runnable Example

```cpp
#include <iostream>
#include <memory>
#include <cx/core/static_vec.hpp>

int main() {
    cx::StaticVec<std::unique_ptr<int>, 2> vec;
    if (!vec.try_push(std::make_unique<int>(10))) return 1;
    if (!vec.try_push(std::make_unique<int>(20))) return 2;

    if (auto top = vec.try_pop(); top && *top) {
        std::cout << "popped=" << **top << " remaining=" << vec.size() << '\n';
    }
    return 0;
}
```

## Verification Summary (`build/static-vec`)

Retained evidence in [build/static-vec/evidence.json](../../build/static-vec/evidence.json) (initial baseline + compile-only negatives) and [build/static-vec/assignment-fix.json](../../build/static-vec/assignment-fix.json) (post-fix ordinary + Strict re-verification; private CXC `3a74ba2a...`, ordinary `-I support`, `-Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion -Werror`, zero unsafe grants):
- Ordinary C++23 (`assignment-fix.json`): `rc=0`, `PASS core_static_vec checks=89` (all initial checks plus copy/move self-assignment, construct-only assignment traits, and throwing-copy / throwing-move assignment from size-3 source into size-1 target failing on the 3rd element, verifying `size() == 2`, exact live/destroyed counts, and complete cleanup on `clear()`).
- Strict C++23 (`assignment-fix.json`, `-fcx-safety=strict -DCX_STATIC_VEC_STRICT_TEST`): `rc=0`, `PASS core_static_vec checks=52` (zero warnings, zero unsafe blocks; executes both new copy- and move-assignment operators).
- Compile-only negatives (`evidence.json`, `-fsyntax-only`): `neg_rvalue_try_at` (deleted `try_at(size_t) &&`) and `neg_copy_moveonly_static_vec` (copy disabled for move-only `T`) both rejected (`rc=1`).
