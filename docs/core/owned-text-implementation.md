# CX Core 18.5 Increment: Owning `cx::Text`

[CX Core Design Proposal](../core.md) · [Values, Errors and Memory](values.md) · [Borrowed Text & Byte Views](text-implementation.md)

**Status:** Focused C++23 source increment on branch `agy-neon-owned-text` (base `d00dc3c`). Adds owning `cx::Text` in a new header [owned_text.hpp](../../support/cx/core/owned_text.hpp) without mutating [text.hpp](../../support/cx/core/text.hpp), [result.hpp](../../support/cx/core/result.hpp), [bounded.hpp](../../support/cx/core/bounded.hpp), [core.hpp](../../support/cx/core.hpp), `cx-index/`, or `tools/sync_cxcore.py`. Package/module wiring into the next `cxcore` release version is left to the coordinator. Does **not** claim complete ROADMAP 18.5/Core, custom allocators, freestanding support, or Lean/Formal proofs.

## Public API (`support/cx/core/owned_text.hpp`)

`cx::Text` privately owns a `std::string` whose bytes are strictly validated RFC 3629 Unicode scalar UTF-8 (reusing the accepted validation rules from `support/cx/core/text.hpp`).

| Member | Signature / Contract |
| --- | --- |
| Default constructor | `Text() noexcept = default` — valid empty UTF-8 owner. No unchecked public constructor from `std::string`, `std::string_view`, `const char *`, `cx::Bytes`, or `std::nullptr_t`. |
| Copy | `Text(const Text &)` / `operator=(const Text &)` — standard owning `std::string` copy semantics. |
| Move | `Text(Text &&other) noexcept` / `operator=(Text &&other) noexcept` — transfers ownership via `swap` so both destination and moved-from source remain guaranteed valid UTF-8 (moved-from source is explicitly empty; self-move preserves `*this`). |
| `Text::from_utf8(Bytes)` | `[[nodiscard]] static Result<Text, TextError> from_utf8(Bytes input)` — validates UTF-8 before allocating owned storage; preserves embedded NUL and exact bytes; no normalization or replacement. |
| `Text::from_utf8(std::string_view)` | `[[nodiscard]] static Result<Text, TextError> from_utf8(std::string_view input)` — validates via `detail::find_first_invalid_utf8` before allocating. (`from_utf8(std::nullptr_t) = delete`.) |
| `utf8()` | `[[nodiscard]] std::string_view utf8() const & noexcept`; `&&` and `const &&` overloads are `= delete`. Read-only view; no mutable access. |
| `view()` | `[[nodiscard]] Result<TextView, TextError> view() const & noexcept`; `&&` and `const &&` overloads are `= delete`. Returns a checked borrowed `cx::TextView` over the owned bytes. |
| `byte_size()`, `empty()`, `code_points()` | `[[nodiscard]] ... const noexcept` — byte count, emptiness, and Unicode scalar value count (not grapheme clusters). |
| `operator==`, `operator<=>` | `noexcept` — unsigned byte comparison (matches Unicode scalar order, preserves embedded NULs), returning `std::strong_ordering`. |

## Allocation, Error, and Lifetime Notes

- **`Result` does not imply `noexcept`:** `Result<Text, TextError>` reports UTF-8 validation errors (`cx.text.invalid_utf8` with exact `byte_offset()`). Invalid UTF-8 fails before allocation. Standard `std::string` allocation failures propagate transparently as `std::bad_alloc` / `std::length_error` under hosted configurations; no custom allocator framework is added in this increment.
- **Owning error lifetime:** `cx::TextError` stores only `{byte_offset_, kind_, operation_}` (unchanged layout and IDs) and safely outlives ephemeral input buffers.
- **`std::expected::operator->()` caveat:** Deleting `utf8() &&` / `utf8() const &&` and `view() &&` / `view() const &&` rejects direct rvalue borrows such as `(*Text::from_utf8("hi")).utf8()`, `std::move(t).utf8()`, and `make_const_text().view()`. Note that standard C++23 `std::expected::operator->()` returns a raw pointer (`Text *`), turning `Text::from_utf8("hi")->utf8()` into an lvalue dereference; callers should bind the owned `Text` to a local variable before borrowing.
- **CXC Strict moved-from checks:** Under `-fcx-safety=strict`, reading a moved-from `cx::Text` before reinitialization is rejected with `[CX2002]`, while reinitializing it (`moved = other;`) restores normal use. In ordinary C++23, the moved-from `cx::Text` is guaranteed empty and valid UTF-8.

## Runnable Example

```cpp
#include <array>
#include <cstddef>
#include <iostream>
#include <cx/core/owned_text.hpp>

int main() {
    // Construct from raw UTF-8 bytes (embedded NUL and multibyte UTF-8 preserved).
    const std::array<std::byte, 8> raw{
        std::byte{'h'}, std::byte{'i'}, std::byte{0x00},
        std::byte{'C'}, std::byte{'a'}, std::byte{'f'},
        std::byte{0xC3}, std::byte{0xA9},
    };
    auto maybe_text = cx::Text::from_utf8(cx::Bytes(raw));
    if (!maybe_text) {
        std::cerr << maybe_text.error().code()
                  << " at byte " << maybe_text.error().byte_offset() << '\n';
        return 1;
    }

    const cx::Text text = std::move(*maybe_text);
    auto borrowed = text.view();
    if (!borrowed) return 2;
    auto word = borrowed->slice_bytes(3, 5);
    if (!word) return 3;

    std::cout << "bytes=" << text.byte_size()
              << " cps=" << text.code_points()
              << " slice=" << word->utf8() << '\n';
    return 0;
}
```

Compile and run with any C++23 compiler or CXC using ordinary `-I support`:

```sh
/path/to/cxc -std=c++23 -fcx-safety=strict -Wall -Wextra -Wpedantic -Werror -I support tests/core_owned_text.cpp -o core_owned_text
./core_owned_text
```

## Verification Summary (`build/ot`)

Retained evidence in [build/ot/evidence.json](../../build/ot/evidence.json):
- Ordinary C++23 (`-std=c++23 -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion -Werror -O2 -I support`): compiled and ran `tests/core_owned_text.cpp` (`PASS core_owned_text checks=97`, including post-move empty-state and self-move checks).
- Strict C++23 (`-std=c++23 -fcx-safety=strict -DCX_OWNED_TEXT_STRICT_TEST` + same warnings/flags, zero unsafe grants): compiled and ran `tests/core_owned_text.cpp` (`PASS core_owned_text checks=87`).
- Compile-only `-fsyntax-only` negatives: `neg_rvalue_utf8` (`(*cx::Text::from_utf8("hi")).utf8()`), `neg_const_rvalue_view` (`make_ct().view()`), and `neg_utf8_mutation` (`t.utf8()[0] = 'x'`) all rejected cleanly.
- Full UTF-8 boundary and oracle validation is inherited from the already-accepted `build/tv` / `build/tv2` `TextView` evidence (unchanged `support/cx/core/text.hpp`).

## Package integration

The accepted owning Text header now ships in `cxcore@0.3.0` and is exported by `cx.core`. Linux and Windows offline Strict C++29 user projects both completed add, lock, build and run. The earlier source-increment evidence above remains scoped to its original branch; existing 0.1.0 and 0.2.0 package materials were preserved.
