# CX Core File References and In-Memory Snapshots

`support/cx/fs/ref.hpp` adds `cx::fs::FileRef`, a small owner of an already checked `cx::Path`. Constructing or copying a `FileRef` performs no filesystem I/O. `bytes()` and `text()` synchronously open a fresh `cx::fs::File` for each call, use the existing bounded `cx::io` read helpers, and explicitly close the stream on every returned success or failure. A thrown standard allocation exception propagates normally; the local `File` destructor remains the cleanup fallback during stack unwinding.

`support/cx/fs/snapshot.hpp` adds an owning, read-only replay of bytes collected through a `FileRef`. It is in-memory storage, not a disk or filesystem snapshot.

## Exact Public Signatures

```cpp
namespace cx::fs {

enum class ContentErrorCode : std::uint8_t {
    open_failed,
    read_failed,
    close_failed,
};

enum class ContentOperation : std::uint8_t {
    open_read,
    read_bytes,
    read_text,
    close,
};

class ContentError {
public:
    ContentError() = delete;
    ContentErrorCode kind() const noexcept;
    ContentOperation operation_id() const noexcept;
    std::string_view domain() const noexcept;
    std::string_view code() const noexcept;
    std::string_view operation() const noexcept;
    std::optional<FileError> file_error() const noexcept;
    std::optional<cx::io::ReadError<FileError>> read_error() const noexcept;
    std::optional<FileError> secondary_close_error() const noexcept;
};

class FileRef {
public:
    explicit FileRef(cx::Path path) noexcept;
    const cx::Path& path() const & noexcept;
    void path() && = delete;
    void path() const && = delete;

    cx::Result<cx::Buffer, ContentError>
    bytes(cx::io::ReadOptions options = {}) const &;
    void bytes(cx::io::ReadOptions = {}) && = delete;
    void bytes(cx::io::ReadOptions = {}) const && = delete;

    cx::Result<cx::Text, ContentError>
    text(cx::io::ReadOptions options = {}) const &;
    void text(cx::io::ReadOptions = {}) && = delete;
    void text(cx::io::ReadOptions = {}) const && = delete;
};

FileRef file(cx::Path path) noexcept;
cx::Result<FileRef, cx::PathError> file(std::string_view path);
template <std::size_t N>
    requires(N > 0)
cx::Result<FileRef, cx::PathError> file(const char (&path)[N]);

class Snapshot {
public:
    Snapshot() = delete;
    Snapshot(const Snapshot&) = delete;
    Snapshot& operator=(const Snapshot&) = delete;
    Snapshot(Snapshot&&) noexcept;
    Snapshot& operator=(Snapshot&&) noexcept;

    std::size_t size() const noexcept;
    bool empty() const noexcept;
    cx::Bytes bytes() const & noexcept;
    void bytes() && = delete;
    void bytes() const && = delete;
    cx::io::SpanReader reader() const & noexcept;
    void reader() && = delete;
    void reader() const && = delete;
};

cx::Result<Snapshot, ContentError>
snapshot(const FileRef& source, cx::io::ReadOptions options = {});

} // namespace cx::fs

namespace cx {
fs::FileRef file(Path path) noexcept;
Result<fs::FileRef, PathError> file(std::string_view path);
template <std::size_t N>
    requires(N > 0)
Result<fs::FileRef, PathError> file(const char (&path)[N]);
}
```

The displayed `ContentError` and `Snapshot` methods are read-only accessors; their constructors or internal factories are not exposed beyond the declarations shown. The bounded character-array overload removes a final NUL terminator when present and preserves preceding bytes so `Path::from_utf8` can report an interior NUL. No raw `const char*` overload is provided. A `cx::Path` overload adopts its argument by value; passing an lvalue copies the path, while passing an rvalue moves it.

## Read Behavior and Errors

- Both content methods use a fixed 16 KiB stack scratch array and pass it to `cx::io::read_bytes` or `cx::io::read_text`. The default `ReadOptions::max_bytes` remains the Core default of 16 MiB; callers can provide a different bound.
- `bytes()` returns an owning `cx::Buffer`. `text()` returns owning, strictly validated UTF-8 `cx::Text`; malformed or truncated UTF-8 reports the exact byte offset through the contained `io::ReadError<FileError>`.
- `ContentError::code()` returns one stable content status code: `cx.fs.content_open_failed`, `cx.fs.content_read_failed`, or `cx.fs.content_close_failed`. `operation()` identifies `FileRef::open_read`, `io::read_bytes`, `io::read_text`, or `File::close`.
- `file_error()` is populated for open or primary close failures. `read_error()` preserves the complete `io::ReadError<FileError>` on a read failure, including its `reason`, `consumed`, optional `cause`, `progressKnown`, and optional `utf8Offset`. `secondary_close_error()` is populated only when the read itself failed and its subsequent explicit close also failed. The read failure remains primary.
- Content errors retain no paths, file content, or raw string pointers. Standard allocation failures from Core containers and path conversion are exceptions and are not translated to `ContentError` or `PathError`.
- The operations are synchronous. They add no event loop, retry, or hidden I/O scheduler.

## Snapshot Behavior and Limits

`snapshot(source, options)` calls `source.bytes(options)` and moves the resulting private `Buffer` into `Snapshot`. There is no public constructor from a `Buffer`, and the captured buffer is not exposed mutably. `bytes()` returns a borrowed `cx::Bytes` view. Every `reader()` call returns a separate `cx::io::SpanReader` starting at byte zero, so readers can advance independently over the captured sequence.

Borrowed `Bytes` views and readers depend on the owning `Snapshot`. They are invalidated by its destruction, move construction, or move assignment. The snapshot owns the captured bytes and can replay them while alive, but the read does not guarantee source point-in-time consistency. It does not lock the file, require an immutable filesystem, provide cryptographic proof, or represent a disk snapshot. No hashes are calculated.

When the byte limit is reached, the existing bounded reader uses at most a one-byte probe to distinguish exact EOF from excess input. A limit failure can therefore consume up to `max_bytes + 1` source bytes before the file is explicitly closed. The failed read is not a resume token.

## Example

[`examples/core-file-content/main.cpp`](../../examples/core-file-content/main.cpp) accepts a caller-created UTF-8 path, reads it as bytes and text, captures a snapshot, and creates two independent readers over that capture.

## Verification Status

This implementation is explicitly untested. No tests, compilation, or validation were run for this increment.
