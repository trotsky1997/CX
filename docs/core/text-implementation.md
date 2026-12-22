# CX Core 18.5 Increment: Byte Views, Checked Borrowed UTF-8 Text, and Multi-Version `cxcore` (`0.2.0`)

[CX Core Design Proposal](../core.md) · [Values, Errors and Memory](values.md) · [Evidence and Acceptance](evidence.md) · [Bounded Integers & `cxcore@0.1.0` Record](bounded-implementation.md)

**Status:** Narrow independent source candidate for ROADMAP 18.5 layered on top of the source-published `cxcore@0.1.0` baseline (`4be98d1` / `main`). ROADMAP checkboxes remain unchanged. This document records the exact implemented borrowed-view subset, multi-version package ownership separating immutable `0.1.0` from candidate `0.2.0`, error/ABI/lifetime contracts, verification scope, and diagnosed compiler/platform limitations. It does **not** claim complete ROADMAP 18.5 coverage, complete CX Core delivery, freestanding support, a published `0.2.0` or SDK release, or any Lean / CX Formal proof (CX Formal remains deferred).

## Multi-Version Package Ownership

| Release | Status | Package Directory (`source.project` / `source.path`) | Manifest Identity | Files | `source.sha256` |
| --- | --- | --- | --- | --- | --- |
| `cxcore@0.1.0` | Published historical (immutable, read-only verified) | `cx-index/sources/cxcore` (`cxcore` / `.`) | `name = "cxcore"`, `version = "0.1.0"` | 7 (`LICENSE`, `cx.toml`, `src/cx.core.cppm`, `safety.hpp`, `core.hpp`, `result.hpp`, `bounded.hpp`) | `677e8b4140c143e7ce2d180bcf6e91ea0a896d7d8a2dce9f55c41b9d8d65d63f` |
| `cxcore@0.2.0` | Active development candidate (synced from `support/cx/`) | `cx-index/sources/cxcore-0-2-0` (`cxcore-0-2-0` / `.`) | `name = "cxcore"`, `version = "0.2.0"` | 8 (above 7 updated + `src/cx/core/text.hpp`) | `f1287f86308dc6915a81a744ad6f7948b0489aebff539b283b33fc43c062dc73` |

- `source.project` is a checkout identifier distinct from `package.name` and must match `^[a-z][a-zA-Z0-9_-]{0,62}$` (`cxcore-0-2-0` is valid; dotted IDs such as `cxcore-0.2.0` are rejected by `cx index check`).
- Published `cxcore@0.1.0` materials under [cx-index/sources/cxcore/](../../cx-index/sources/cxcore/) and its `0.1.0` record in [cx-index/index.json](../../cx-index/index.json) are frozen and never modified or refreshed by `tools/sync_cxcore.py --write`. Any drift or tampering in a published release aborts before the first filesystem write and requires a new version instead.
- Do **not** mix `0.1.0` and `0.2.0` headers or `cx.core` BMIs across translation units; build all consumers and BMIs from the same pinned release.

## Implemented Files

- [text.hpp](../../support/cx/core/text.hpp): Authoritative C++23 definitions for `cx::Bytes`, `cx::MutableBytes`, `cx::TextView`, `cx::TextError`, `cx::TextErrorCode`, and `cx::TextOperation`.
- [core.hpp](../../support/cx/core.hpp): Includes `core/text.hpp` alongside unchanged `core/result.hpp` and `core/bounded.hpp`.
- [cx-index/sources/cxcore-0-2-0/](../../cx-index/sources/cxcore-0-2-0/): Active `cxcore@0.2.0` package (`cx.toml`, Apache-2.0 `LICENSE`, `src/cx.core.cppm` re-exporting the same global-module entities with zero duplicated types, and deterministic copies of all 5 canonical `support/cx/` headers).
- [cx-index/sources/cxcore/](../../cx-index/sources/cxcore/): Preserved byte-exact frozen `cxcore@0.1.0` 7-file package (`677e8b41...`).
- [cx-index/index.json](../../cx-index/index.json): Preserves `cxcore@0.1.0` (`677e8b41...`) and all unrelated packages/bindings (`aurora-image`, `aurora-model`, `cx-model`, `fmt`, `bindings`), and appends `cxcore@0.2.0` (`source.project = "cxcore-0-2-0"`, `source.path = "."`, `source.sha256 = "f1287f86..."`).
- [sync_cxcore.py](../../tools/sync_cxcore.py): Multi-version (`cxcore-sync/2`) verifier and active-only synchronizer. Explicitly separates immutable `PUBLISHED_RELEASES` (read-only per-file & digest verification in Phase 1 before any write) from `ACTIVE_RELEASE` (`0.2.0` at `cxcore-0-2-0`), validates all release entries (not only `versions[-1]`), and preserves all existing destination-parent / reparse-point / regular-file / TOML / index preflight contracts.
- [core_text_test.cpp](../../tests/core_text_test.cpp): Standalone C++23 runtime, `constexpr`, `noexcept`, ABI/trait, exhaustive 1/2-byte + bounded 3/4-byte oracle, all-1,112,064-Unicode-scalar + all-2,048-surrogate, multilingual, embedded-NUL, failure-offset, and exhaustive slice/split-point test suite.
- [core_text.py](../../tests/core_text.py) and [core_package.py](../../tests/core_package.py): Maintainer verification runners covering multi-version sync, historical immutability, `0.1.0` cold lock compatibility, `0.2.0` workflows, module/header interop, and Portable diagnostics.

Existing [safety.hpp](../../support/cx/safety.hpp), [result.hpp](../../support/cx/core/result.hpp), and [bounded.hpp](../../support/cx/core/bounded.hpp) remain byte-for-byte unchanged (`sizeof(cx::Error) == 2`, `cx::Result<T, E> == std::expected<T, E>`).

## Exact Implemented Subset

### Byte Views (`cx::Bytes`, `cx::MutableBytes`)

| Symbol | Definition & Contract |
| --- | --- |
| `cx::Bytes` | `std::span<const std::byte>`. Borrowed immutable byte view with explicit byte length; embedded `0x00` bytes are allowed and preserved. Cannot mutate elements or implicitly convert to `MutableBytes`. |
| `cx::MutableBytes` | `std::span<std::byte>`. Borrowed mutable byte view with explicit byte length; embedded `0x00` bytes are allowed. Implicitly converts to `cx::Bytes`. |

Both byte-view aliases interoperate directly with existing `cx::slice` and `cx::try_at`.

### Text Errors (`cx::TextError`, `cx::TextErrorCode`, `cx::TextOperation`)

To preserve `cx::Error`'s fixed 2-byte ABI and existing arithmetic interfaces unchanged, text validation and byte slicing return `cx::Result<cx::TextView, cx::TextError>` (`std::expected<cx::TextView, cx::TextError>`).

`cx::TextError` is a fixed-size, trivially copyable, standard-layout owning value type (`sizeof(cx::TextError) <= 2 * sizeof(std::size_t)`, `TextError() = delete`). It stores only `TextErrorCode`, `TextOperation`, and `std::size_t byte_offset_`. It never allocates and never stores, borrows, or echoes original caller text, pointers, tokens, or arbitrary context strings.

| `TextErrorCode` | `code()` | `domain()` | `byte_offset()` Semantics |
| --- | --- | --- | --- |
| `TextErrorCode::invalid_utf8` | `"cx.text.invalid_utf8"` | `"cx.text"` | Exact starting byte index of the first invalid or truncated UTF-8 sequence in the input (`0 <= byte_offset() < input.size()`). Equivalently, the byte length of the longest valid UTF-8 prefix (`input.substr(0, err.byte_offset())` is guaranteed valid UTF-8). |
| `TextErrorCode::out_of_range` | `"cx.text.out_of_range"` | `"cx.text"` | Exact violated bound position in `[0, view.byte_size()]`: `0` when `offset < 0`, `offset` when `count < 0`, and `view.byte_size()` when `offset > byte_size()` or `count > byte_size() - offset`. |
| `TextErrorCode::invalid_boundary` | `"cx.text.invalid_boundary"` | `"cx.text"` | Exact offending non-boundary byte index (`0 < byte_offset() < view.byte_size()`): `offset` when the start offset lands inside a multibyte code point (checked first), otherwise `offset + count` when the end offset lands inside a multibyte code point. |

`operation_id()` / `operation()` report `TextOperation::text_check` (`"TextView::check"`), `TextOperation::text_slice_bytes` (`"TextView::slice_bytes"`), or `TextOperation::none` (`""`).

### Checked Borrowed UTF-8 View (`cx::TextView`)

| Interface | Implemented Rules |
| --- | --- |
| Representation & constructors | Private `std::string_view utf8_` (`sizeof(TextView) == sizeof(std::string_view)`), trivially copyable, `constexpr TextView() noexcept = default` (valid empty view), private checked constructor only. No unchecked public constructor, no aggregate initialization, no implicit conversion to `std::string_view`, and no mutable access to backing bytes. |
| `TextView::check(std::string_view) -> Result<TextView, TextError>` | `[[nodiscard]] constexpr noexcept`. Performs strict RFC 3629 / Unicode scalar value UTF-8 validation with zero allocation, replacement, normalization, or locale-dependent conversion. Accepts valid 1-, 2-, 3-, and 4-byte scalar sequences (U+0000..U+D7FF, U+E000..U+10FFFF), including embedded NUL (`0x00`) and empty views. Rejects lone/malformed continuations, overlong encodings (`0xC0..0xC1`, `0xE0 0x80..0x9F`, `0xF0 0x80..0x8F`), UTF-16 surrogates (`0xED 0xA0..0xBF`), scalars `> U+10FFFF` (`0xF4 0x90..0xBF`), invalid lead bytes (`0xF5..0xFF`), and truncated trailing sequences. |
| Temporary owner rejection | Deletes `check(std::nullptr_t)` and a constrained rvalue overload `check(T &&) = delete` for non-lvalue, non-pointer, non-`borrowed_range` types convertible to `std::string_view`, rejecting `std::string&&`, `const std::string&&`, `std::move(s)`, `"..."s`, temporary `char[N]` arrays, and custom owning string rvalues at compile time (including attempts to pass explicit template arguments). Lvalue `std::string&` / `const std::string&`, string literals, and `std::string_view` remain callable. |
| `utf8() -> std::string_view` | `[[nodiscard]] constexpr noexcept`. Returns read-only `std::string_view` preserving exact bytes including embedded NULs. |
| `byte_size() -> std::size_t` | `[[nodiscard]] constexpr noexcept`. Returns byte length (`utf8().size()`). |
| `empty() -> bool` | `[[nodiscard]] constexpr noexcept`. Equivalent to `byte_size() == 0`. |
| `code_points() -> std::size_t` | `[[nodiscard]] constexpr noexcept`. Counts Unicode scalar values (non-continuation bytes), **not** grapheme clusters (e.g., `e` + combining accent U+0301 = 2, ZWJ emoji sequence = 5, regional-indicator flag = 2). |
| `slice_bytes(offset, count) -> Result<TextView, TextError>` | `[[nodiscard]] constexpr noexcept`. Accepts deduced `cx::integer` or `cx::Bounded` (rejecting `bool`, `char`, floating-point, and explicit template-argument overrides via `class... Explicit` guard). Checks `0 <= offset <= byte_size()` and `0 <= count <= byte_size() - offset` without computing `offset + count` before bounding. Requires both `offset` and `offset + count` to be UTF-8 code-point boundaries: allows empty slices `(0, 0)`, `(byte_size(), 0)`, and `(b, 0)` at any boundary `b`, and rejects any split interior offset (including `(mid, 0)`). |
| `operator==` / `operator<=>` | `constexpr noexcept`. Compares full byte sequences (including embedded NULs) in unsigned byte order, which matches Unicode scalar value order for valid UTF-8, with explicit `std::strong_ordering` return type for include-free `import cx.core;` consumers. |

## Lifetime, Mutability, and ABI Assumptions

- **Borrowed view obligation:** `TextView`, `Bytes`, and `MutableBytes` are non-owning views. The caller must keep backing storage alive for the entire lifetime of any `TextView` or sub-slice derived from it.
- **Immutability invariant:** `TextView` validates UTF-8 once in `TextView::check` and relies on backing bytes remaining unmodified while any `TextView` borrows them. Externally mutating backing bytes through another alias invalidates the UTF-8 invariant and requires re-validation via `TextView::check`.
- **Explicitly erased `std::string_view` limit (no false universal lifetime claim):** While `TextView::check` rejects direct temporary owning string arguments (`std::string`, `const std::string`, `std::move(...)`, etc.) at compile time, a caller who explicitly erases a temporary or short-lived owner into a `std::string_view` or raw `const char *` first (`TextView::check(std::string_view(std::string("...")))`) still bears the standard C++ `std::string_view` lifetime and immutability obligation. Under CXC Strict (`-fcx-safety=strict`), local-escape (`CX2004`) and live-borrow mutation/invalidation (`CX2003`, `CX2008`) checks remain active on `TextView` and `Bytes` borrows, but standard C++ compilers do not statically prove arbitrary pointer/alias lifetimes.
- **Global-module attachment and ABI:** All public entities are defined in `support/cx/core/text.hpp` (global module) and re-exported by `cx.core` via `using` declarations. Header-including and module-importing translation units share identical mangled types and ABI. Recompile BMIs and consumers from the same pinned package release; do not mix `0.1.0` and `0.2.0` headers or BMIs.

## Verification

Maintainer verification commands use explicit tool paths (regular users do not need Python or maintainer scripts to consume `cxcore`):

```sh
# Read-only multi-version sync and historical immutability check:
python3 -I tools/sync_cxcore.py --json

# Full TextView & multi-version cxcore verification runner:
python3 -I tests/core_text.py \
  --cx /path/to/cx \
  --cxc /path/to/cxc \
  --index cx-index \
  --work build/tv2 \
  --schema \
  --json-out build/tv2/summary.json

# Pass --skip-runtime-matrix when canonical support/cx/ headers and tests/core_text_test.cpp
# remain byte-identical to previously verified pins, and optionally --gcc / --clang on Linux.
```

Maintainer consumer commands for selecting a local multi-version registry and compiler explicitly:

```sh
# Register a new version directory (run from cx-index/sources/cxcore-0-2-0):
CX_CXC=/path/to/cxc /path/to/cx --json index add --index-dir /abs/path/to/cx-index --owner cx --project cxcore-0-2-0

# Consume cxcore@0.2.0 offline:
CX_INDEX=/abs/path/to/cx-index CX_CXC=/path/to/cxc /path/to/cx --json add cxcore@0.2.0 --index-dir /abs/path/to/cx-index --offline
CX_INDEX=/abs/path/to/cx-index CX_CXC=/path/to/cxc /path/to/cx --json build --locked --offline
CX_INDEX=/abs/path/to/cx-index CX_CXC=/path/to/cxc /path/to/cx --json run --locked --offline
```

Verified scope on native Windows x64 (`cx 0.1.0-dev` + `CXC 0.1.0` expected-alternative-fixed frontend):

1. **Initial full runtime & compile-negative matrix (`build/tv`, byte-identical preserved C++ header & test pins):**
   - `tests/core_text_test.cpp` (`36,847,853` runtime checks per run + `static_assert` `constexpr`/`noexcept`/ABI/trait checks) + standalone `<cx/core/text.hpp>` across all 6 CXC profiles (`support/` ordinary & Strict C++23, C++26, six-flag C++29) plus 2 package-copy profiles (ordinary `-I`, zero `-isystem`, zero unsafe grants).
   - Compile-negative suites (compile-only `-fsyntax-only`, never executed): 81 header negatives (27 x `{C++23, C++26, six-flag C++29}`), 21 module negatives (7 x `{C++23, C++26, six-flag C++29}` Strict), and 5 CXC Strict borrow-safety negatives (`CX2004`, `CX2004`, `CX2003`, `CX2008`, `CX2004`).
2. **Multi-version `0.1.0` + `0.2.0` verification (`build/tv2`):**
   - **Initial development-snapshot multi-version sync & immutability (before the Error formatter release seal):** Read-only `tools/sync_cxcore.py --json` (`cxcore-sync/2`) verifies immutable 7-file `0.1.0` (`677e8b41...`) and active 8-file `0.2.0` (`f1287f86...`). Rejects 4 historical `0.1.0` tamper cases (file modification, stray `text.hpp`, tampered `0.1.0` index SHA, tampered `0.1.0` index project) and 5 active `0.2.0` metadata/parent-chain preflight cases (`toml` version mismatch, `index` project mismatch, regular-file parent, in-process `S_IFLNK` and `FILE_ATTRIBUTE_REPARSE_POINT`) in BOTH check and `--write` with zero file mutations. At that unsealed development snapshot, active `0.2.0` drift/missing `text.hpp` was repairable via `--write` while keeping `0.1.0` and all unrelated index entries byte-identical. The current `0.2.0` now includes `Error::format_into`, has the sealed eight-file digest `9a5e1f68ff98a10afcef8a2b8697e06e0073a267d7f2d045957096338cccf4f7`, and is immutable: `--write` is a read-only no-op or rejects drift. Future changes require a new version; see [package lifecycle](package-lifecycle.md).
   - **`0.1.0` compatibility & live `cx index add`:** Locks a `0.1.0` user project against a `0.1.0`-only snapshot, runs real `cx --json index add --owner cx --project cxcore-0-2-0`, replays the exact original `0.1.0` `cx.lock` cold (no `.cx/`, fresh private cache) against the dual-version index (still pinning `677e8b41...`), and confirms `cxcore@0.1.0` rejects `cx::TextView`.
   - **Active `0.2.0` module, mixed-TU, and offline workflows:** Standalone `<cx/core/text.hpp>` against `cxcore-0-2-0/src`, 6/6 include-free `import cx.core;` profiles, 3/3 Strict mixed-TU module+header linking & ordering profiles, real offline locked C++23 (`add cxcore@0.2.0`, `release`), C++26 (`add cxcore@0.2.0`), and six-flag C++29 (`add cxcore` unpinned -> resolves `0.2.0` / `cxcore-0-2-0`) projects (`complete: true, unsafeBlocks: 0, unsafeFunctions: 0, diagnostics: []`), plus full offline bundle fresh-cache replay after deleting the temporary index snapshot.

## Diagnosed Limitations and Explicitly Deferred Scope

### Diagnosed Compiler / Tool / Platform Limitations (Not Concealed)

1. **Known `cx index add` automation-schema gap (`format = "cx-index-edit/1"`):**
   - Official `cx --json index add` succeeds cleanly with `format = "cx-index-edit/1"`, `added = ["cxcore@0.2.0"]`, `changed = true`, `schema = 1`. The current `schema/automation.schema.json` does not yet include a branch for `cx-index-edit/1` (tracked separately). All other `cx --json` calls are strictly validated against `schema/automation.schema.json` without weakening the schema; the raw `cx-index-edit/1` responses are retained verbatim under `build/tv2/`.
2. **Same-TU `import cx.core;` before `#include <cx/core/text.hpp>` on Windows/UCRT CXC:**
   - Fails in GCC/UCRT `<cwchar>` / `<wchar.h>` when re-parsing C/libstdc++ headers after global-module-fragment import under the current private Windows CXC SDK (which does not include the newer source-published module-class-tag merge fix). Place `#include` before `import` or use `import cx.core;` alone; do not claim raw import-first is fixed on this SDK.
3. **Portable mode (`-fcx-portable` / `cx check --portable`):**
   - Reported separately without hiding `text.hpp` under `-isystem` or weakening checks. Both direct `cxc -std=c++23 -fcx-portable -I cx-index/sources/cxcore-0-2-0/src` on `text.hpp` and `cx check --portable` on the locked C++23 `cxcore@0.2.0` text project exit with code `1` and report `[CX3003]` ("portable access requires a proven bound or checked access") on bounded `std::string_view::operator[]` indexing inside `find_first_invalid_utf8`.
4. **Host coverage:**
   - Executed on native Windows x64; independent Linux validation with GCC, Clang, and newer CXC is performed separately by the parent review environment.

### Explicitly Deferred (Not Claimed Implemented)

- **Owning text and byte containers:** `cx::Text` (`Text::from_utf8(Bytes)`), `cx::Buffer` (`bytes()`, `clone(resource)`, `reserve`).
- **Paths, filesystem, and I/O:** `cx::Path` (`native`, `from_utf8`, `to_text`, `join`, `parent`, `filename`), file handles, streaming copy, short-write recovery, atomic replace, and OS fast paths.
- **Unicode algorithms beyond scalar UTF-8 validation:** grapheme clustering, normalization (NFC/NFD/NFKC/NFKD), case folding, collation, locale-sensitive segmentation, and Unicode data-version reporting.
- **Other scope exclusions:** complete ROADMAP 18.5 or complete CX Core, freestanding profile verification, published `0.2.0` / SDK release, and Lean / CX Formal proofs.
