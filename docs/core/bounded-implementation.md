# CX Core 18.4 First Increment: Bounded Integers and Checked Arithmetic

[CX Core Design Proposal](../core.md) · [Values, Errors and Memory](values.md) · [Evidence and Acceptance](evidence.md) · [Existing Safety Support](../../support/cx/safety.hpp)

**Status:** Narrow first implementation increment of ROADMAP 18.4. ROADMAP checkboxes remain unchanged. This document records the exact implemented subset, verification scope, and diagnosed compiler limitations. It does **not** claim all of ROADMAP 18.4, complete memory/numeric safety, or any Lean / CX Formal proof (CX Formal remains deferred).

## Implemented Files

- [result.hpp](../../support/cx/core/result.hpp): Minimal C++23 `cx::Result<T, E = Error>`, `cx::ok()`, `cx::Error`, `cx::ErrorCode`, and `cx::CoreOperation`.
- [bounded.hpp](../../support/cx/core/bounded.hpp): `cx::Bounded<T, Lo, Hi>`, `cx::try_cast`, `cx::try_add`, `cx::try_sub`, `cx::try_mul`, `cx::try_div`, `cx::try_mod`, `cx::try_shl`, `cx::at`, `cx::try_at`, and `cx::slice`.
- [core_bounded_test.cpp](../../tests/core_bounded_test.cpp): Runtime, `constexpr`, `noexcept`, trait/concept, exhaustive 8-bit, wide 16/32/64-bit, and indexing/slicing test suite.
- [core_bounded_app.cpp](../../tests/core_bounded_app.cpp): Standalone user program fixture built through CX/CXC.
- [core_bounded.py](../../tests/core_bounded.py): Focused maintainer runner covering standard compilers, compile-negative cases, `safety.hpp` compatibility, and CX/CXC Strict/Portable/Legacy checks.

Existing [safety.hpp](../../support/cx/safety.hpp) (`cx::integer`, `cx::checked_*`, `cx::saturating_*`, `cx::wrapping_*`, `cx::truncating_cast`, `cx::optional_ref`, `cx::span`) is kept completely unchanged.

## Exact Implemented Subset

### Result and Error (`support/cx/core/result.hpp`)

| Symbol | Contract |
| --- | --- |
| `cx::Result<T, E = Error>` | Hosted C++23 alias for `std::expected<T, E>`. |
| `cx::ok() -> Result<void>` | `[[nodiscard]] constexpr noexcept`, no allocation. |
| `cx::Error` | Fixed-size, trivially copyable, owning value type (no default constructor, no heap allocation, no `std::string_view` members, never stores raw caller inputs). Exposes `kind()`, `operation_id()`, `code()`, `domain()`, `operation()`, and `operator==`. |

Stable machine-readable codes returned by `Error::code()`:

| `ErrorCode` | `code()` | Triggered By |
| --- | --- | --- |
| `ErrorCode::out_of_range` | `"cx.core.out_of_range"` | `Bounded::make`, `try_cast`, `try_at`, `slice` |
| `ErrorCode::overflow` | `"cx.core.overflow"` | `try_add`, `try_sub`, `try_mul`, `try_div(min, -1)`, `try_mod(min, -1)`, `try_shl` mathematical overflow |
| `ErrorCode::division_by_zero` | `"cx.core.division_by_zero"` | `try_div(_, 0)`, `try_mod(_, 0)` |
| `ErrorCode::invalid_shift` | `"cx.core.invalid_shift"` | `try_shl` when shift count `< 0` or `>= bit_width(T)`, or when signed LHS `< 0` |

### Bounded Integers and Checked Arithmetic (`support/cx/core/bounded.hpp`)

All arithmetic and factory functions are `[[nodiscard]]`, `constexpr`, `noexcept`, allocation-free, and validate mathematical preconditions before executing any narrowing cast or potentially undefined operation. Input-type parameters on `Bounded::make`, `try_cast` (after the intentional destination type `T`), `try_add/sub/mul/div/mod`, `try_shl`, `try_at`, and `slice` are preceded by an empty `class... Explicit` guard pack constrained with `sizeof...(Explicit) == 0`, preventing explicit template argument overrides from narrowing or converting arguments before validation.

| Interface | Implemented Rules |
| --- | --- |
| `cx::Bounded<T, Lo, Hi>` | Requires `cx::integer<T>`, non-cv `T`, representable `Lo`/`Hi` (standard C++ NTTP narrowing rejection), and `Lo <= Hi`. Private `T value_`, deleted default constructor, private value constructor, trivially copyable (`sizeof(Bounded<T, Lo, Hi>) == sizeof(T)`), no implicit conversion to `T`, no mutable reference getter. Copy, move, assignment, and `<=>`/`==` preserve `[Lo, Hi]`. |
| `Bounded<T, Lo, Hi>::make(U x) -> Result<Bounded>` | Deduces `U` with `cx::integer<U>` and rejects explicit template argument overrides (`make<uint8_t>(257)`, `make<int>(3.5)`), `bool`, character types, floating-point, enums, implicit-converting user types, and `Bounded`. Compares original value via `std::cmp_less`/`std::cmp_greater` before narrowing to `T`. |
| `b.value() -> T` | Returns stored `T` by value (`const noexcept`). |
| `cx::try_cast<T>(U x) -> Result<T>` | Accepts intentional destination `try_cast<T>(x)` while rejecting explicit input-type overrides (`try_cast<uint8_t, uint8_t>(257)`). Requires non-cv `cx::integer<T>` and `cx::integer<U>`. Validates via `std::in_range<T>(x)` before casting. |
| `cx::try_add/sub/mul/div/mod(T a, U b) -> Result<T>` | Requires deduced `cx::integer<T>`, `cx::integer<U>`, non-cv `T`, and `std::same_as<T, U>`, rejecting mixed types and explicit template overrides (`try_add<uint8_t>(256, uint8_t{1})`). Pre-checks overflow, division by zero, and signed `min / -1` / `min % -1` before computing. |
| `cx::try_shl(T x, U shift) -> Result<T>` | Requires deduced non-cv `cx::integer<T>` and `cx::integer<U>`, rejecting explicit overrides (`try_shl<uint8_t, uint8_t>(257, 256)`). Rejects `shift < 0`, `shift >= digits(make_unsigned_t<T>)`, and negative signed `x` with `cx.core.invalid_shift`; checks mathematical `x * 2^shift <= max(T)` via `x <= (max_val >> count)` before unsigned shift, returning `cx.core.overflow` otherwise. |
| `cx::at(container, Bounded<T, Lo, Hi>) -> Element&` | Overloaded for lvalue built-in arrays `Element (&)[N]`, lvalue `std::array<Element, N>` (`&` and `const &`), `std::span<Element, N>`, and `cx::span<Element, N>` with `N != std::dynamic_extent`. Statically requires `N > 0 && 0 <= Lo <= Hi < N`. Preserves `const` and deletes rvalue overloads for owning arrays. |
| `cx::try_at(range, index) -> Result<std::reference_wrapper<Element>>` | Accepts deduced `cx::integer` or `cx::Bounded` (rejects explicit overrides such as `try_at<Range&, uint8_t>`). Requires `random_access_range`, `sized_range`, borrowable range (rejects rvalue owning containers), and real lvalue `range_reference_t` (rejects proxy references such as `std::vector<bool>`). Conditional `noexcept` matches `std::ranges::size(range)`, local iterator materialization/destruction (`std::ranges::iterator_t<Range>(std::ranges::begin(range))`), and lvalue indexing (`std::declval<iterator_t<Range>&>()[Diff{0}]`). Always re-checks `0 <= index < size` at runtime and preserves `const`. |
| `cx::slice(range, offset, count) -> Result<std::span<Element>>` | Accepts deduced `cx::integer` or `cx::Bounded` for `offset` and `count` (rejects explicit overrides such as `slice<Range&, uint8_t, uint8_t>`). Requires `contiguous_range`, `sized_range`, borrowable range, and lvalue element reference. Checks `0 <= offset <= size` then `0 <= count <= size - offset` without computing `offset + count`. Allows empty tail slices `(size, 0)` and preserves `const`. |

## Verification

Run the focused maintainer test runner from the repository root (restricting `PATH` automatically for child toolchains):

```bash
python3 -I tests/core_bounded.py \
  --gcc /path/to/g++ --clang /path/to/clang++ --cx /path/to/cx \
  --work build/core-bounded-verify --schema \
  --json-out build/core-bounded-verify/summary.json
```

Python and `jsonschema` are maintainer test prerequisites. Ordinary header
consumers require a hosted C++23 compiler and `-I /path/to/CX/support`.

What is verified:

1. **Exhaustive & Wide Runtime + `constexpr`/`noexcept` Suite** ([core_bounded_test.cpp](../../tests/core_bounded_test.cpp)): 938,193 runtime checks plus `static_assert` coverage of traits, `constexpr`, `noexcept`, owning-ID `Error` string rejection, explicit template-argument override rejection, const/lifetime constraints, ref-qualified lvalue-throwing and copy-throwing random-access iterator `try_at` exception propagation, exhaustive 8-bit signed/unsigned arithmetic and shifts ($2 \times 5 \times 65{,}536$ binary pairs + shift sweeps), 8-bit `Bounded::make` sweeps, 16/32-bit boundary + SplitMix64 matrices, 64-bit signed/unsigned matrices against an independent pure-ISO-C++23 128-bit oracle, cross-signedness casts/bounds, dynamic `try_at` invalidation after `resize`/`clear`, and exhaustive small-domain `slice` + `SIZE_MAX` wrap-around attacks. Executed on GCC 16, Clang 23, Clang 23 trapping UBSan (`-fsanitize=undefined -fsanitize-trap=undefined`), and CXC.
2. **Existing `safety.hpp` Compatibility**: [safety_support.cpp](../../tests/safety_support.cpp) compiled and executed on GCC 16 and CXC.
3. **Compile-Negative Suite**: 43 standalone `-fsyntax-only` translation units per compiler (129 total across GCC 16, Clang 23, and CXC, without relying on `-Werror`) verifying rejection of invalid ranges, narrowing NTTP bounds, non-integer types, cv-qualified types, default/direct construction, implicit conversions, mutable `.value()` aliases, rejected factory types, explicit template input-argument overrides (`make<uint8_t>`, `make<int>(3.5)`, `try_cast<uint8_t, uint8_t>`, `try_add/sub/mul/div/mod<uint8_t>`, `try_shl<uint8_t, uint8_t>`, `try_at<Range&, uint8_t>`, `slice<Range&, uint8_t, uint8_t>`), temporary string / `string_view` arguments to `cx::Error`, mixed arithmetic types, out-of-range `at`, rvalue containers, `std::vector<bool>` proxies, and `const` mutation through `try_at`/`slice`.
4. **Real CX/CXC User Program Integration** ([core_bounded_app.cpp](../../tests/core_bounded_app.cpp)):
   - `[safety] mode = "strict"`: `cx run`, `cx safety report` (`complete: true`, `unsafeBlocks: 0`, `unsafeFunctions: 0`, `diagnostics: []`), and `cx build --release` all pass with `-I include` (no weakened checks or unsafe blocks).
   - Strict negative checks: `CX2003` (`try_at` borrow invalidated by `vector::push_back`), `CX2004` (returning `cx::slice` of a local `std::vector`), and `CX1003` (raw pointer dereference) are all rejected.
   - `[safety] mode = "legacy"`: `cx run` matches Strict output.

## Diagnosed Compiler Limitations and Deferred Scope

### Diagnosed CXC 0.1.0 Strict / Portable Limitations (Not Hidden)

1. **`--portable` (`-fcx-portable`) rejects `cx::try_*` and `cx::at` in non-system headers:**
   - Running `cx check --portable` on [core_bounded_app.cpp](../../tests/core_bounded_app.cpp) with `-I include` reports `CX3008` (inside `try_add`/`try_sub`/`try_mul`), `CX3005` (inside `try_div`/`try_mod`), and `CX3007` (inside `try_shl`).
   - Running `cx check --portable` on `cx::at(std::array, Bounded)` reports `CX3003` at `arr[static_cast<std::size_t>(index.value())]`.
   - Root cause: CXC 0.1.0's portable checker currently recognizes `cx::checked_*` from system-included `cx/safety.hpp`, does not yet recognize the new `cx::try_*` Result-returning primitives, and does not propagate `Bounded<T, Lo, Hi>` class invariants or guard-branch bounds across `index.value()` / `std::cmp_*` inside user-included template headers. `tests/core_bounded.py` explicitly verifies and records these diagnostics rather than weakening Strict/Portable policy or hiding the header under `-isystem`.
2. **Strict `CX2004` on temporary `std::unexpected` in borrowing `Result` functions:**
   - In CXC 0.1.0 Strict, a function returning `std::expected<BorrowType, Error>` (such as `cx::Result<std::span<T>>` or `cx::Result<std::reference_wrapper<T>>`) triggers a false-positive `CX2004` ("returning a borrow of a temporary object") if it returns a temporary `std::unexpected(Error{...})` directly, even though the unexpected alternative holds only an owning `Error`.
   - Inside [bounded.hpp](../../support/cx/core/bounded.hpp), `cx::Error` is an owning enum-ID type (no `std::string_view` fields) and `try_at`/`slice` return `inline constexpr std::unexpected<Error>` constants, which passes Strict cleanly while preserving real `CX2003`/`CX2004` detection on caller borrows. User functions that return `Result<std::span<T>>` using an ad-hoc temporary `std::unexpected(...)` may still encounter this CXC 0.1.0 frontend limitation until CXC distinguishes the value and error alternatives of `std::expected`.

### Explicitly Deferred

- Remaining ROADMAP 18.4 items: named module `cx.core`, freestanding profile verification, CXC portable-mode recognition of `cx::try_*` and `cx::Bounded` invariants, and Lean 4 model/proof obligations (CX Formal is deferred).
- ROADMAP 18.1/18.2 items beyond the initial private-type isolation below: `Error::native_code()`, `Error::with_context()`, `Error::format_into()`, `Error::progress()`, optional `std::source_location`, multi-error `ValidationErrors`, the remaining public-name migrations, package/module boundaries and final SDK delivery.

## Adoption by CX itself

CX moves CLI exception and subprocess-result types into
`cx::internal::Failure` and `cx::internal::ProcessResult`. It keeps their stored
data and CLI JSON behavior while freeing `cx::Error` and `cx::Result<T>` for the
public value API. No compatibility alias retains either conflicting public name.
`tests/core_cli_types.cpp` is compiled with both include orders by GCC, Clang and
CXC, checking the public expected alias and the private subprocess-return type.

`cxrt` uses `try_cast` for explicit worker requests on both hosts. On POSIX it also
checks the original page count/page size before multiplication with `try_mul`.
An unavailable or unrepresentable memory observation retains the existing memory
fallback; it cannot wrap into a different budget. This adoption adds no unsafe
grant and keeps the C/C++ runtime interfaces unchanged. The runtime fixture pins
the required Core headers as real source inputs.

The frozen adoption input `0c69e977ff8853c20f91132d8222a686785db194`, fingerprint
`82da1a7e82e55f42c4eae746b5bbdd07cec81d6ee8bce7c2b6fb76426d75e7f1`,
passed complete 119-unit, zero-cache C++29 CX builds on both hosts. Every project
unit used the six experimental profile flags. Both source trees, live objects,
five products, producers and complete compiler SDKs were checked after testing.

| New-product validation | Linux | Native Windows |
| --- | --- | --- |
| CX SHA-256 | `d94a14d7731c1c60f7ffd7f45616231bfc5fd113b9aa420bf7f2c80e8d5cc703` | `4d5b4fa146e6a31b7718634b85c1738c0502393d88747ae5eb25e3e8c9a51320` |
| Runtime checks / calls | 80 / 27 | 62 / 21 |
| Strict calls | 101 | 101 |
| Typed and built-in Cpp2 diagnostic cases | 34 | 34 |
| Argument catalogue checks / commands | 248 / 72 | 248 / 72 |

Original ISO C17 and C++29 clients linked and ran against the actual new runtime
archives. Linux passed 418 related suite calls; Windows additionally reran the
four C++23 arithmetic configurations, 129 compile-negative cases and six
Core/CLI include-order checks through the new CX host. Both hosts checked the
CXC include orders. Linux exercised POSIX page observations; Windows exercised
its own memory API. The resource-budget observations are host-dependent.

Initial missing developer formatter/Clang prerequisites and harness failures
were retained before successful reruns with private approved tools. Existing
C++29 octal deprecation warnings were retained. These are single-generation
source-adoption builds, not a new joint two-generation proof or released Core
SDK. The published `.1` application remains on its separate `8117` input.
Own-project practice and complete Core roadmap tasks remain open. Implicit
interval arithmetic on `Bounded` values remains deliberately excluded: callers
extract `.value()` or use explicit `try_*` operations and revalidate into a
target `Bounded` range.
