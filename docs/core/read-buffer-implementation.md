# CX Core Bounded Whole-Stream Readers (`cx::io::read_bytes` and `cx::io::read_text`)

This increment adds bounded synchronous whole-stream reading helpers in `support/cx/core/read.hpp` (included from `support/cx/core.hpp`), reusing `cx::Buffer`, `cx::Text`, `cx::Bytes`, `cx::MutableBytes`, and the existing `cx::io::Read` reader protocol (`read_some(MutableBytes) -> Result<Read, E>`).

## Public API (`namespace cx::io`)

- `inline constexpr std::size_t default_read_max_bytes = 16 * 1024 * 1024;` (16 MiB)
- `struct ReadOptions { std::size_t max_bytes = default_read_max_bytes; };`
- `enum class ReadFailure : std::uint8_t`:
  - `empty_scratch` (`"cx.io.empty_scratch"`)
  - `limit_exceeded` (`"cx.io.limit_exceeded"`)
  - `no_progress` (`"cx.io.no_progress"`)
  - `reader_error` (`"cx.io.reader_error"`)
  - `invalid_count` (`"cx.io.invalid_count"`)
  - `invalid_utf8` (`"cx.text.invalid_utf8"`)
- `template <class E> struct ReadError`:
  - `ReadFailure reason` and `constexpr std::string_view code() const noexcept`
  - `std::size_t consumed` — confirmed source bytes consumed before failure (or previously confirmed lower bound when `progressKnown == false`)
  - `std::optional<E> cause` — original endpoint error for `reader_error`
  - `bool progressKnown` — `false` for `invalid_count` (or theoretical `SIZE_MAX` probe overflow)
  - `std::optional<std::size_t> utf8Offset` — exact byte offset in the complete stream for `invalid_utf8`
  - Preserves foundational 2-byte `cx::Error` unchanged and never stores or echoes input bytes.
- `read_bytes(Reader &reader, MutableBytes scratch, ReadOptions options = {}) -> Result<Buffer, ReadError<E>>`
- `read_text(Reader &reader, MutableBytes scratch, ReadOptions options = {}) -> Result<Text, ReadError<E>>`

## Semantics and Contracts

- **Whole-input semantics**: Success occurs only at EOF with total size `<= options.max_bytes` (inclusive).
- **Non-empty caller-owned scratch**: `scratch` must be non-empty even when `max_bytes == 0`; empty scratch fails immediately with `empty_scratch` and zero reader calls. No hidden second scratch buffer is allocated.
- **One-byte overflow probe**: Requests never exceed `min(scratch.size(), max_bytes - collected)`. If `collected == max_bytes` without observing `eof`, a single 1-byte probe (`scratch.first(1)`) distinguishes exact-limit EOF (`Read{0, true}` -> success) from overflow (`Read{1, _}` -> `limit_exceeded` with `consumed == max_bytes + 1` and no byte appended past `max_bytes`). At most `max_bytes + 1` source bytes are ever consumed.
- **Zero-progress and errors**:
  - `Read{0, false}` fails immediately with `no_progress` (no busy-loop).
  - Endpoint errors (`std::unexpected(e)`, including `would_block`) propagate immediately as `reader_error` with `cause = e` and confirmed prior `consumed` count under the existing zero-progress-on-error endpoint contract (no retries).
  - Oversized counts (`count > requested`) fail before copying or accumulating with `invalid_count`, `progressKnown = false`, and `consumed` left at the previously confirmed lower bound.
  - Endpoints are never closed or flushed.
- **No resumable token / no partial ownership on error**: On any failure, collected bytes are discarded rather than returned, and `ReadError::consumed` is a diagnostic/accounting count rather than a resumable stream token.
- **UTF-8 handling in `read_text`**: Delegates bounded collection to `read_bytes`, then validates once at EOF via `cx::Text::from_utf8(collected.bytes())`. Multi-byte UTF-8 sequences split across arbitrary chunk sizes validate cleanly, embedded NUL is preserved, bytes are never silently replaced, and invalid or truncated UTF-8 reports `ReadFailure::invalid_utf8` (`"cx.text.invalid_utf8"`) with exact stream byte offset in `utf8Offset`.
- **Allocation**: `read_bytes` and `read_text` return owning `Buffer`/`Text` and perform ordinary standard allocation; allocation failures (`std::bad_alloc` / `std::length_error`) propagate normally.

## Example

```cpp
#include <cx/core.hpp>
#include <array>

std::array<std::byte, 64> scratch{};
cx::io::SpanReader reader(input_bytes);
auto text = cx::io::read_text(reader, scratch, {.max_bytes = 4096});
```

## Verification

- Verified on Windows (`windows-x64-gnu`) with private CXC in both ordinary C++23 and Strict C++23 (`-fcx-safety=strict -Wall -Wextra -Werror`) using ordinary `-I support` (`tests/core_read.cpp`, `CORE_READ_OK`; evidence in `build/read-buffer/evidence.json`).
- Linux C++29 Strict with all six profile flags also compiles and runs this
  focused header test (`CORE_READ_OK`).
- Immutable `cxcore@0.7.0` exports the helpers from `cx.core`. The real
  [core-read user project](../../examples/core-read) passes offline add, lock,
  two-unit cold C++29 Strict build and run on both Linux and native Windows.
  Its content, one-byte overflow probe and zero-limit empty read are checked
  without textual Core headers or a standard-library module.
- The user example scopes its const input view to each reader's block. A view
  kept live across both blocks is conservatively rejected by the fixed older
  SDK's imported-call borrow analysis; both original failures are retained.
  No checker exemption or library change was used to accept this increment.
