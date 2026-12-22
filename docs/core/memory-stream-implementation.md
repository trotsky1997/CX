# CX Core 18.5 Increment: Borrowed In-Memory Stream Adapters (`SpanReader`, `SpanWriter`)

[CX Core Design Proposal](../core.md) · [Values, Errors and Memory](values.md) · [Files and Streams](io.md)

**Status:** Focused C++23 source increment on branch `agy-neon-memory-stream` (base `4b9efae`). Implements `cx::io::SpanReader`, `cx::io::SpanWriter`, and `cx::io::MemoryStreamError` in [memory_stream.hpp](../../support/cx/core/memory_stream.hpp) against the generic `cx::io` stream protocol in [stream.hpp](../../support/cx/core/stream.hpp) without modifying `stream.hpp`, other Core headers, `cx-index/`, or `tools/sync_cxcore.py`. Does **not** include OS/async I/O, seek/reset frameworks, owning buffers, global registries, or Formal proofs.

## Public API (`support/cx/core/memory_stream.hpp`)

All types live in `namespace cx::io`:

| Symbol / Member | Signature & Contract |
| --- | --- |
| `MemoryStreamError` | `enum class MemoryStreamError : std::uint8_t { no_space };` with `error_code(MemoryStreamError) -> std::string_view` (`"cx.io.no_space"`). |
| `SpanReader` | Synchronous borrowed reader over `cx::Bytes`. `SpanReader() = delete; explicit constexpr SpanReader(Bytes source) noexcept`. |
| `SpanReader::position()`, `remaining()` | `[[nodiscard]] constexpr std::size_t ... const noexcept`. |
| `SpanReader::read_some(MutableBytes)` | `[[nodiscard]] Result<Read, MemoryStreamError> read_some(MutableBytes destination) noexcept`. Copies `min(destination.size(), remaining())` bytes with overlap-safe byte copying and advances `position()` by that exact count. Zero-length requests return `Read{0, false}` without inferring EOF or changing `position()`. Nonzero requests set `eof = true` when consuming the final bytes or when `remaining() == 0`. |
| `SpanWriter` | Synchronous borrowed writer over `cx::MutableBytes`. `SpanWriter() = delete; explicit constexpr SpanWriter(MutableBytes destination) noexcept`. |
| `SpanWriter::position()`, `remaining()` | `[[nodiscard]] constexpr std::size_t ... const noexcept`. |
| `SpanWriter::write_some(Bytes)` | `[[nodiscard]] Result<std::size_t, MemoryStreamError> write_some(Bytes source) noexcept`. Zero-length writes succeed with `0` without touching memory (even when full). Nonzero writes when `remaining() > 0` copy `min(source.size(), remaining())` bytes with overlap-safe byte copying and advance `position()`. Nonzero writes when `remaining() == 0` fail with `MemoryStreamError::no_space` and zero new progress. |

### Integration with `cx::io::read_exact` / `cx::io::write_all`

- `read_exact(SpanReader &, MutableBytes)`:
  - Exact remaining read succeeds even though `read_some` sets `eof = true` on the final chunk.
  - Oversized request returns `TransferError{TransferFailure::end_of_stream, confirmed_prefix, std::nullopt, true}`.
  - Zero-length request returns `0` without probing the reader or inferring EOF.
- `write_all(SpanWriter &, Bytes)`:
  - Requests within capacity succeed with total written bytes.
  - Over-capacity requests write the remaining prefix on the first `write_some` call, then fail on the next call with `TransferError{TransferFailure::operation_error, confirmed_prefix, MemoryStreamError::no_space, true}` (zero new progress on the failing call).
  - Zero-length request returns `0` even at full capacity.

## Lifetime, Mutability, Overlap, and Concurrency Contracts

- **Borrowed, non-owning, zero allocation:** Constructing `SpanReader(Bytes)` or `SpanWriter(MutableBytes)` from a span does **not** take ownership or erase the caller's lifetime obligation. The caller must keep the underlying storage alive for the entire lifetime of the adapter.
- **Backing-storage mutability:** For `SpanReader`, external mutation of the borrowed source bytes while reading breaks determinism/contents; for `SpanWriter`, the caller must prevent unsynchronized external aliasing of the borrowed destination bytes.
- **Overlap-safe byte copying:** `copy_bytes_overlap_safe` guards zero-length spans before touching pointers, compares span addresses using ISO C++ total pointer ordering (`std::less<const void *>`), and copies forward (`dst < src`) or backward (`dst > src`) via indexed span elements. This stays overlap-safe for identical, shift-left, and shift-right overlapping buffers without raw pointer arithmetic, `reinterpret_cast`, or `[[cx::unsafe]]`. (Under CXC Strict, constructing overlapping mutable and immutable spans onto the same local array at the same time is intentionally rejected as a conflicting live borrow `CX2001`.)
- **Synchronous & single-threaded:** All operations complete synchronously before returning, never block on OS handles, and are **not** thread-safe without external synchronization.

## Runnable Example

```cpp
#include <array>
#include <cstddef>
#include <iostream>
#include <cx/core/memory_stream.hpp>

int main() {
    const std::array<std::byte, 4> input{
        std::byte{0x43}, std::byte{0x58}, std::byte{0x00}, std::byte{0x21},
    };
    std::array<std::byte, 4> output{};

    cx::io::SpanReader reader(cx::Bytes{input});
    cx::io::SpanWriter writer(cx::MutableBytes{output});

    std::array<std::byte, 2> tmp{};
    while (reader.remaining() > 0) {
        auto r = reader.read_some(cx::MutableBytes{tmp});
        if (!r) return 1;
        auto w = cx::io::write_all(writer, cx::Bytes{tmp}.subspan(0, r->count));
        if (!w) return 2;
        if (r->eof) break;
    }

    std::cout << "copied=" << writer.position() << " remaining=" << writer.remaining() << '\n';
    return 0;
}
```

## Verification Summary (`build/memory-stream`)

Retained evidence in [build/memory-stream/evidence.json](../../build/memory-stream/evidence.json) (private CXC `3a74ba2a...`, ordinary `-I support`, `-Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion -Werror`, zero unsafe grants):
- Ordinary C++23: `rc=0`, `PASS core_memory_stream checks=56` (includes all 3 overlap directions for `SpanReader` and `SpanWriter`).
- Strict C++23 (`-fcx-safety=strict -DCX_MEMORY_STREAM_STRICT_TEST`): `rc=0`, `PASS core_memory_stream checks=46` (zero warnings, zero unsafe blocks).
