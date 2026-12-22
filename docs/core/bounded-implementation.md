# CX Core 18.1 / 18.4 / 18.9 Increment: Bounded Integers, `cxcore` Package, and `cx.core` Module

[CX Core Design Proposal](../core.md) · [Values, Errors and Memory](values.md) · [Evidence and Acceptance](evidence.md) · [Existing Safety Support](../../support/cx/safety.hpp)

**Status:** Narrow implementation increment of ROADMAP 18.1, 18.4, and 18.9. ROADMAP checkboxes remain unchanged. This document records the exact implemented subset, package/module design, verification scope, and diagnosed compiler/platform limitations. It does **not** claim final Core SDK delivery, complete ROADMAP 18.1/18.4/18.9 coverage, complete memory/numeric safety, or any Lean / CX Formal proof (CX Formal remains deferred).

## Implemented Files

- [result.hpp](../../support/cx/core/result.hpp): Authoritative C++23 `cx::Result<T, E = Error>`, `cx::ok()`, `cx::Error`, `cx::ErrorCode`, and `cx::CoreOperation`.
- [bounded.hpp](../../support/cx/core/bounded.hpp): Authoritative C++23 `cx::Bounded<T, Lo, Hi>`, `cx::try_cast`, `cx::try_add`, `cx::try_sub`, `cx::try_mul`, `cx::try_div`, `cx::try_mod`, `cx::try_shl`, `cx::at`, `cx::try_at`, and `cx::slice`.
- [core.hpp](../../support/cx/core.hpp): Authoritative C++23 umbrella header including `core/result.hpp` and `core/bounded.hpp`.
- [cx-index/sources/cxcore/](../../cx-index/sources/cxcore/): Self-contained, dependency-free native indexed CX package (`cx.toml`, Apache-2.0 `LICENSE`, `src/cx.core.cppm`, and deterministic header copies under `src/cx/`).
- [cx-index/index.json](../../cx-index/index.json): Registers `cxcore@0.1.0` (exporting `cx.core`) via `cx-index/1` while preserving existing `cx-model`, `fmt`, `aurora-*`, and `bindings` records byte-for-byte.
- [sync_cxcore.py](../../tools/sync_cxcore.py): Deterministic synchronization and drift-check command between `support/cx/` and `cx-index/sources/cxcore/src/cx/`, plus `cx-index/index.json` digest verification.
- [examples/core-bounded/](../../examples/core-bounded/): Concise runnable C++23 Strict example (`cx.toml`, `src/main.cpp`, `tests/basic.cpp`) consuming `import cx.core;`.
- [core_bounded_test.cpp](../../tests/core_bounded_test.cpp): Runtime, `constexpr`, `noexcept`, trait/concept, exhaustive 8-bit, wide 16/32/64-bit, and indexing/slicing test suite.
- [core_bounded_app.cpp](../../tests/core_bounded_app.cpp): Standalone user program fixture built through CX/CXC.
- [core_bounded.py](../../tests/core_bounded.py): Focused maintainer runner covering standard compilers, compile-negative cases, `safety.hpp` compatibility, CLI type isolation, and CX/CXC Strict/Portable/Legacy checks.
- [core_package.py](../../tests/core_package.py): Focused maintainer runner covering `sync_cxcore.py` drift rejection, standalone package headers, mixed-TU module/header linking in C++23 and six-flag C++29 Strict, include/import ordering diagnostics, and offline `cx add`/lock/build/run/test/bundle-replay workflows.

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

The original header/adoption input was verified as follows. The later package
input changes the comparison definition and has its own tool versions and
acceptance below; the earlier 119-unit builds do not cover that new input.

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

The temporary-unexpected finding above belongs to the original `f7b1cf54` /
`b55901ff` frontend baselines. The subsequent [CXC selected-alternative fix](https://github.com/trotsky1997/CXC/blob/d716f1b8d1519e0adbd08db927fd0954103063df/docs/expected-alternatives.md)
passed both-host checks using new `626ef5c4` / `baf41e90` frontends. It is
source-published separately and does not replace the `.1` release. The independent
Linux package acceptance below uses `626ef5c4`; the retained Neon Windows package
run uses its original `b55901ff` tool.

- Remaining ROADMAP 18.1/18.4/18.9 items: final Core SDK bundling/delivery, freestanding profile verification, CXC portable-mode recognition of `cx::try_*` and `cx::Bounded` invariants, continuous cross-host CI integration, and Lean 4 model/proof obligations (CX Formal is deferred). Independent Linux GCC/Clang package verification is recorded below.
- ROADMAP 18.2+ items beyond the initial private-type isolation below: `Error::native_code()`, `Error::with_context()`, `Error::format_into()`, `Error::progress()`, optional `std::source_location`, multi-error `ValidationErrors`, the remaining public-name migrations, and higher-level packages (`cx-io`, `cx-system`, `cx-async`, `cx-net`, `cx-http`).

## Native Indexed Package (`cxcore`) and Named Module (`cx.core`)

### Ownership, Metadata Contract, and Defensive Synchronization

- **Single authoritative header source:** `support/cx/safety.hpp`, `support/cx/core.hpp`, `support/cx/core/result.hpp`, and `support/cx/core/bounded.hpp` own the C++23 header definitions.
- **Standalone package boundary:** `cx-index/sources/cxcore/` contains `cx.toml` (`cpp = 23`, `consumer-cpp = [23, 26, 29]`, `exports = ["cx.core"]`, `[safety] mode = "strict"`), Apache-2.0 `LICENSE`, `src/cx.core.cppm`, and deterministic non-symlink copies of the four authoritative headers under `src/cx/`. Header consumers outside CX can compile directly with `-std=c++23 -I cx-index/sources/cxcore/src` (using `<cx/core.hpp>`, `<cx/core/bounded.hpp>`, `<cx/core/result.hpp>`, and `<cx/safety.hpp>`).
- **TOML/index contract checked by [sync_cxcore.py](../../tools/sync_cxcore.py):** Parses `cx-index/sources/cxcore/cx.toml` with stdlib `tomllib` and verifies `[package]` (`name == "cxcore"`, semver `version`, `cpp`, `exports == ["cx.core"]`, `license == "Apache-2.0"`, optional `consumer-cpp` bounds), `[safety].mode == "strict"`, and absence of dependencies/native/generate sections against `cx-index/index.json` (`packages.cxcore.owner == "cx"`, latest release `version`/`cpp`/`exports`/`dependencies == {}`, `source.project == "cxcore"`, `source.path == "."`, and real `source.sha256`).
  - Intentionally preserved / non-derived fields: `metadataTarget` in `index.json` (host-recorded by `cx index add`, validated non-empty and never rewritten by `--write`), `package.repository` and `package.consumer-cpp` in `cx.toml` (not stored in `cx-index/1` release records), and all unrelated `packages` / `bindings` entries in `cx-index/index.json` (kept byte-equivalent).
- **Defensive write preflight assumptions:** Default `python3 tools/sync_cxcore.py` (or `--json`) is strictly read-only. In `--write` mode, before the **first** `mkdir`, copy, or write, every authoritative input, package directory, destination parent directory chain up to the canonical checkout root, and destination file is preflighted via `os.lstat` / `isjunction` / Windows `FILE_ATTRIBUTE_REPARSE_POINT` and canonical root containment, and all TOML/index metadata contracts are validated. Any preflight or metadata failure aborts with zero mutations, preserving all source and index bytes. This preflight checks static tree integrity before writing; it does **not** claim OS-level atomic immunity against arbitrary concurrent directory replacement (TOCTOU) by another process.

### Module Ownership, ABI Interoperability, and Minimal Reviewed Header Change

- **Global-module attachment:** `cx-index/sources/cxcore/src/cx.core.cppm` includes `"cx/core.hpp"` in the global module fragment (`module;`) and re-exports the public Core API via `export namespace cx { using ::cx::...; }` (`Bounded`, `CoreOperation`, `Error`, `ErrorCode`, `Result`, `at`, `integer`, `ok`, `slice`, `try_add`, `try_at`, `try_cast`, `try_div`, `try_mod`, `try_mul`, `try_shl`, `try_sub`). Every public type and function remains attached to the global module rather than module `cx.core`, avoiding incompatible module-attached mangling or duplicate `cx::Error` / `cx::Result` / `cx::Bounded` definitions when module-importing and header-including translation units link together.
- **Minimal structural change to `support/cx/core/bounded.hpp`:** Replaced `constexpr auto operator<=>(const Bounded &) const noexcept = default;` with an explicit `constexpr std::strong_ordering operator<=>(const Bounded &other) const noexcept` body comparing `value_`. With a defaulted `auto operator<=>`, GCC/CXC's global-module-fragment pruning and instantiation-point lookup for `std::strong_ordering` caused `import cx.core;` consumers that did not also `#include <compare>` or `import std;` to fail to instantiate `cx::Bounded<T, Lo, Hi>`. The integer-constrained definition retains the tested return type (`std::strong_ordering`), `constexpr`, `noexcept`, ordering behavior, representative sizes/alignment and trivial copyability. Matched header/module cross-TU programs link and run; this is not a universal ABI proof. `support/cx/safety.hpp` and `support/cx/core/result.hpp` remain unchanged.
  - **Version/BMI mixing restriction:** Old defaulted `auto operator<=>` and new user-provided `std::strong_ordering operator<=>` definitions must **not** be mixed across header and BMI versions; rebuild consumers and the `cx.core` BMI from the same pinned package headers.

### Module/Header Interoperability & Diagnosed Limitations

- **Include-free / `import std`-free consumer:** Verified a consumer containing only `import cx.core;` (no `#include`, no `import std;`) with checked `Bounded::make` presence, `constexpr` and `noexcept` assertions, and full ordering comparisons (`==`, `!=`, `<`, `<=`, `>`, `>=`, `<=>`) across all four CXC combinations: C++23 ordinary, C++23 Strict, six-flag C++29 ordinary, and six-flag C++29 Strict.
- **Mixed translation units and `consumer-cpp = [23, 26, 29]`:** Mixed-TU module + header linking is verified under CXC Strict in both C++23 (`-std=c++23 -fmodules`) and the six-flag C++29 profile (`-std=c++29 -fmodules -freflection -fcontracts -fcontract-evaluation-semantic=enforce -fpattern-matching`), linking a module-only consumer (`import cx.core;`), a header-only translation unit (`#include <cx/core.hpp>` / `<cx/core/bounded.hpp>` from both `cx-index/sources/cxcore/src` and `support/`), and a linking application sharing `cx::Bounded`, `cx::Error`, `cx::Result<T>`, `cx::Result<void>`, `cx::Result<std::reference_wrapper<const int>>`, and `cx::Result<std::span<const int>>`. Offline `cx add`/lock/check/build/run/test/safety workflows are verified for all three advertised `consumer-cpp` modes (`23`, `26`, and six-flag `29`). GCC 16 / Clang 23 standalone header checks remain parent Linux checks.
- **Same-TU include/import ordering:**
  - **Supported:** `#include <cx/core.hpp>`, `#include <cx/core/bounded.hpp>`, `#include <cx/core/result.hpp>`, or `#include <cx/safety.hpp>` *before* `import cx.core;` compiles cleanly in both C++23 and six-flag C++29 Strict. Pre-including the standard headers before `import cx.core;` and then `#include <cx/core.hpp>` also compiles cleanly, confirming zero ownership conflicts in `cxcore`'s own declarations.
  - **Unsupported on Windows/UCRT CXC:** Raw `import cx.core;` *before* `#include <cx/core.hpp>` or `#include <cx/core/bounded.hpp>` (without pre-including standard headers) fails in GCC/UCRT `<wchar.h>` (`error: conflicting declaration 'struct _Mbstatet'`) when re-parsing C/libstdc++ headers after GMF import. Place `#include` directives before `import` declarations or use a single entry style per translation unit.
  - **Linux baseline distinction:** With the frozen `626ef5c4` frontend, raw import-before-header works in C++23, while the same six-flag C++29 order fails on glibc `union pthread_attr_t`. Original source, BMI, command and diagnostics are retained. A separate compiler candidate repairs these cases; it does not retroactively change the package run or establish arbitrary-order interoperability for the published SDK.
  - **Subsequent accepted compiler source:** The [module/header identity fix](https://github.com/trotsky1997/CXC/blob/329a2a393ec19202abd1de09da6b1a3453b11548/docs/module-header-interoperability.md) is now source-published. Its separately verified `20dec47c` Linux and `38cde61b` Windows frontends pass the original Core orderings, focused regressions and compile-only Strict corpus. These newer private SDK checks do not alter the frozen package baseline above or replace existing public SDK assets.
- **Portable mode via `import cx.core;`:** Running `cx check --portable` on `examples/core-bounded` still reports `CX3003`, `CX3005`, and `CX3008` (the same diagnosed CXC 0.1.0 Portable limitations as the header path; `cxcore` headers are not hidden as system headers).
- **Windows path-length boundary:** The selected Windows CXC/UCRT filesystem implementation failed to enumerate a 272-character staging path during `cx fetch --all-locked --from`. The path shape is `<project>/.cx/.cx-locked-<24-hex>/<64-hex>/src/cx/core/bounded.hpp` (+129 characters beyond the project root). Independent diagnosis confirmed both `LongPathsEnabled=1` and a `longPathAware` CX executable; this was not evidence that the OS setting was disabled. The first failure remains under `build/core-package-verify/`. A short `--work` path such as `build\cp-review` only bounds this package test; a production Windows filesystem fix is independently under validation.

### Package Verification Command

```sh
python3 -I tests/core_package.py \
  --cx /path/to/cx --cxc /path/to/cxc \
  --index cx-index --work build/core-package \
  --schema --json-out build/core-package/summary.json
```

Python and `jsonschema` are maintainer prerequisites. Pass `--gcc` and `--clang`
to extend the native standalone header checks beyond CXC. Pass
`--skip-bounded-matrix` only when repeating Python/test/doc checks with
byte-identical reviewed headers. Keep tool versions and actual code-generation
targets in the report; a compiler that only has a WASM backend cannot establish
native runtime results.

### Frozen Package Acceptance

The focused package input is `4be98d1f1bef2973fd9f0ddb2fe25b5dc5e3235b`.
Its CX source-group fingerprint is
`b25d6501cd70b0f9b6604b7abfa1088555afff1fb61d629aac32cf067e752917`.
The seven package files total 33,740 bytes and have source digest
`677e8b4140c143e7ce2d180bcf6e91ea0a896d7d8a2dce9f55c41b9d8d65d63f`.
Native Windows and Linux export checks matched every package byte. The index's
`metadataTarget = "windows-x64-gnu"` records metadata generation provenance;
it is not a Windows-only consumer restriction.

Neon's retained native Windows package runs cover the import-only profiles,
mixed-TU clients, C++23/26/29 offline consumer workflows and corrected sync
contracts. They use CX `f989c108` and the original CXC `3a74ba2a` / `b55901ff`
frontend. The final review rerun keeps the earlier arithmetic run and skips its
unchanged large matrix; a restricted live junction check reports its permission
skip explicitly.

Independent Linux validation uses CX `d94a14d7`, CXC driver `e754917f`, frontend
`626ef5c4`, and SDK manifest
`168ef82d0c9de4643b8282a9c1f1716ab4c71975adec4f60993b67a889f0ef09`.

| Linux package-input validation | Result |
| --- | --- |
| `core_package.py` | 138 actual subprocesses; C++23/26/six-flag29 locked/offline user workflows, mixed header/module clients, 12 compile-only module rejections and fresh-cache bundle replay pass |
| Header arithmetic | CXC, GCC 16.1.1 and Clang 22.1.6 each run 938,193 checks |
| `core_bounded.py` regression | Four runtime suites, including Clang 22 trapping UBSan, total 3,752,772 checks; 129 compile-only rejections and Strict/Portable/Legacy regression pass |
| Explicit comparison contract | CXC23/26/29 ordinary/Strict plus GCC16/Clang22 compile and run; type, layout, extreme ordering, constexpr and noexcept checks pass |
| Existing Clang 23.1.6 WASI tool | Three positive and 43 negative native-target syntax checks; WASM-only backend, no native code-generation/runtime claim |
| Model compatibility | Seven cases / ten calls, including reflection, constraint rejection and indexed C++23/29 Strict consumers |
| Defensive sync | Metadata/preflight rejection before writes, a live owned POSIX directory-link rejection, and two unchanged-byte `--write` repetitions pass |

The complete independent record contains 372 testcase subprocesses and 48
CX JSON responses checked against the source automation Schema. The source
inputs, whole compiler SDK, CX closure and 162 retained test products have
recorded identities. The bounded runner itself returned normal `SystemExit(0)`;
its outer maintenance logger initially misclassified that exit, and the original
log and correction are retained separately. No rejected program was executed.
This is package/source acceptance, not a new 119-unit CX build, joint bootstrap,
Core SDK release, complete Core implementation or new Formal proof.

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
