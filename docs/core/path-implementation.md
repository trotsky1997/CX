# CX Core 18.5 Increment: Owning `cx::Path`

[CX Core Design Proposal](../core.md) · [Values, Errors and Memory](values.md) · [Borrowed Text & Byte Views](text-implementation.md) · [Owning Text](owned-text-implementation.md)

**Current source-package status:** Owning `cx::Path`, `PathError` and their enums are included in sealed `cxcore@0.4.0`, its umbrella header and `import cx.core`. The runnable [core-copy example](../../examples/core-copy/README.md) passed offline add/lock/build/run with the fixed Linux and Windows CX/CXC pairs in the six-flag C++29 Strict profile. This is source-package acceptance, not a newly released SDK or completion of all filesystem I/O, containment, freestanding or Formal work.

**Initial candidate record (historical):** Focused C++23 source increment on branch `agy-neon-path` (base `1f8c8e1`). Adds owning `cx::Path` and `cx::PathError` in a new header [path.hpp](../../support/cx/core/path.hpp) including only `owned_text.hpp` (not the umbrella `core.hpp`). Preserves all existing `Error`, `TextError`, `TextView`, `Text`, `core.hpp`, `cx-index/`, and `tools/sync_cxcore.py` files untouched. Package/module wiring into the next `cxcore` version is left to the coordinator. Does **not** claim complete ROADMAP 18.5/Core, filesystem I/O, symlink/containment sandboxing, freestanding support, or Lean/Formal proofs.

## Public API (`support/cx/core/path.hpp`)

`cx::Path` privately owns a `std::filesystem::path` guaranteed free of embedded native NUL code units.

| Symbol / Member | Signature & Contract |
| --- | --- |
| `cx::PathError` | Fixed-size, trivially copyable, standard-layout owning error value (`PathError() = delete`). Never allocates and never stores or echoes path bytes or strings. Stable codes: `cx.path.embedded_nul`, `cx.path.invalid_utf8`, `cx.path.invalid_encoding`, `cx.path.non_relative_join`; `domain() == "cx.path"`, `has_offset()` / `offset()`, `operation_id()` / `operation()`. |
| Constructors / ownership | `Path() noexcept = default` (valid empty path). No unchecked public constructor from `std::filesystem::path`, `std::string`, `std::string_view`, `const char *`, or `std::nullptr_t`. Copy uses native `std::filesystem::path` copy semantics. Move construction and assignment (`noexcept`) explicitly empty the moved-from `Path` via `swap` (self-move preserves `*this`). |
| `Path::native(std::filesystem::path)` | `[[nodiscard]] static Result<Path, PathError>` — rejects embedded native NUL (`cx.path.embedded_nul` with code-unit offset). Preserves non-UTF-8 POSIX byte names and Windows UTF-16 verbatim. |
| `Path::from_utf8(std::string_view)` | `[[nodiscard]] static Result<Path, PathError>` — rejects embedded NUL (`cx.path.embedded_nul`) and invalid UTF-8 (`cx.path.invalid_utf8` using `TextView`'s accepted validation logic), then converts locale-independently to native encoding (raw bytes on POSIX, UTF-16 on Windows). `from_utf8(std::nullptr_t) = delete`. |
| `to_text()` | `[[nodiscard]] Result<Text, PathError> to_text() const` — lossless locale-independent conversion to validated owning UTF-8 `cx::Text`. Rejects non-UTF-8 POSIX byte names (`cx.path.invalid_utf8`) and ill-formed Windows UTF-16 surrogates (`cx.path.invalid_encoding`, exact UTF-16 code-unit offset) rather than substituting U+FFFD. |
| `native()` | `[[nodiscard]] const std::filesystem::path &native() const & noexcept`; `&&` and `const &&` overloads are `= delete`. Read-only borrow only. |
| `empty()`, `is_absolute()` | `[[nodiscard]] bool ... const noexcept`. |
| `join(const Path &)` | `[[nodiscard]] Result<Path, PathError> join(const Path &relative) const` — lexical join preserving platform-native separator semantics. Rejects any right-hand operand with `has_root_name()`, `has_root_directory()`, or `is_absolute()` (`cx.path.non_relative_join`), including Windows drive-relative paths (`C:foo`), bare drives (`C:`), root-relative (`\foo`, `/foo`), absolute (`C:\foo`, `/foo`), and UNC (`\\server\share`). |
| `parent()`, `filename()` | `[[nodiscard]] Path ... const` — pure lexical operations returning `Path` (may be empty); never query the filesystem. |
| `operator==` | `noexcept` — compares exact native path strings (`path_.native() == other.path_.native()`) with no implicit normalization. |

## Native Encoding, Allocation, and Lexical / Security Boundaries

- **Locale-independent encoding:** `Path::from_utf8` and `Path::to_text` never use CRT/ANSI locale conversions (`std::filesystem::path(std::string)` on Windows or `path::string()`). On POSIX (`value_type == char`), `Path::native` preserves arbitrary non-UTF-8 byte sequences verbatim and `to_text()` rejects them losslessly. On Windows (`value_type == wchar_t`, 16-bit UTF-16), `Path::native` preserves native UTF-16 verbatim and `to_text()` rejects unpaired surrogates rather than replacing them with U+FFFD.
- **Error vs. exception contract:** `Result<..., PathError>` reports NUL, UTF-8/UTF-16 encoding, and non-relative join errors. It does **not** imply `noexcept`: standard allocation failures (`std::bad_alloc` / `std::length_error`) propagate transparently.
- **Lexical vs. filesystem security boundary:** `join`, `parent`, and `filename` are strictly lexical operations that never normalize automatically and never query the filesystem. Rejecting absolute/root/drive-relative operands in `join` prevents silent base replacement, **not** directory traversal: relative `..` segments are preserved lexically and symlinks/junctions are not resolved. `Path::join` never proves filesystem containment inside an authorized directory.
- **Platform-native separators:** Backslash (`\`) remains an ordinary filename byte on POSIX and a separator on Windows.
- **Borrowing & `std::expected::operator->()`:** Deleting `native() &&` / `native() const &&` rejects direct rvalue borrows such as `make_path().native()`. Because standard C++23 `std::expected::operator->()` returns a pointer (`Path *`), callers should bind owned `Path` values to a local variable before borrowing `native()`.

## Runnable Example

```cpp
#include <iostream>
#include <cx/core/path.hpp>

int main() {
    auto base = cx::Path::from_utf8("workspace");
    auto rel = cx::Path::from_utf8("notes/Caf\xC3\xA9-\xF0\x9F\x9A\x80.md");
    if (!base || !rel) return 1;

    auto joined = base->join(*rel);
    if (!joined) {
        std::cerr << joined.error().code() << '\n';
        return 2;
    }

    const cx::Path full = std::move(*joined);
    auto text = full.to_text();
    auto file = full.filename().to_text();
    if (!text || !file) return 3;

    std::cout << "path=" << text->utf8() << " file=" << file->utf8() << '\n';
    return 0;
}
```

Compile and run with ordinary `-I support`:

```sh
/path/to/cxc -std=c++23 -fcx-safety=strict -Wall -Wextra -Wpedantic -Werror -I support tests/core_path.cpp -o core_path
./core_path
```

## Verification Summary (`build/path`)

Retained evidence in [build/path/evidence.json](../../build/path/evidence.json):
- Ordinary C++23 (`-std=c++23 -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion -Werror -O2 -I support`): `PASS core_path checks=61` (multilingual round-trip, NUL/UTF-8 rejection, Windows drive-relative/root/UNC join rejection, Windows ill-formed UTF-16 surrogate rejection with exact offsets, lexical `parent`/`filename`/unnormalized `..`, copy/move/moved-from empty & self-move).
- Strict C++23 (`-std=c++23 -fcx-safety=strict -DCX_PATH_STRICT_TEST` + same flags, zero unsafe grants): `PASS core_path checks=58`.
- Compile-only `-fsyntax-only` negatives: `neg_rvalue_native_borrow` (`make_p().native()` -> deleted `native() const &&`) and `neg_native_mutation` (`p.native().clear()` -> const discard error) both rejected.
- Compile-time guarded `#else` POSIX test cases (non-UTF-8 native bytes preserved by `native()` and rejected by `to_text()`, plus backslash as ordinary POSIX filename byte) are included in `tests/core_path.cpp` for Linux coordinator execution.
