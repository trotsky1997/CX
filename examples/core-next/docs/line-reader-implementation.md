# Core line reader implementation

`cx::io::LineReader<Reader>` is a synchronous, bounded LF-delimited text reader in `support/cx/core/line_reader.hpp`. It borrows an lvalue `Reader&` for its lifetime and owns its read scratch and pending line bytes. Construction and `next()` may propagate standard allocation exceptions. The class is not copyable or movable, and its rvalue constructor and rvalue `next()` are deleted.

The endpoint must provide `read_some(cx::MutableBytes) -> cx::Result<cx::io::Read, E>`. Each returned count must fit the supplied span. A zero count without EOF is `LineFailure::no_progress`; no retry is made. A successful positive count with EOF is consumed before EOF is handled.

## API

```cpp
struct LineReaderOptions {
    std::size_t max_line_bytes = 64u * 1024u;
    std::size_t buffer_bytes = 4096u;
    bool strip_cr_before_lf = true;
};

enum class LineFailure : std::uint8_t {
    empty_buffer, line_too_long, no_progress, reader_error,
    invalid_count, invalid_utf8, counter_overflow
};

template<class E> struct LineError {
    LineFailure reason;
    std::size_t consumed;
    std::size_t line_number;
    std::optional<E> cause;
    bool progressKnown;
    std::optional<std::size_t> text_byte_offset;
};

template<class Reader> class LineReader {
public:
    explicit LineReader(Reader&, LineReaderOptions = {});
    auto next() & -> Result<std::optional<Text>,
        LineError<typename detail::read_result<Reader>::error_type>>;
};
```

`nullopt` means clean EOF with no pending bytes. An empty `Text` is a real empty line, including a final LF or CRLF. LF is removed. With `strip_cr_before_lf`, exactly one immediately preceding CR is also removed; a CR elsewhere is preserved. Embedded NUL is preserved. UTF-8 is strict RFC 3629 and may cross any read boundary. A final nonempty unterminated line is returned once at EOF.

The maximum counts raw line bytes before stripping, and includes LF when present. Thus a CRLF line counts both terminator bytes; the returned text excludes both. An unterminated final line may contain up to the configured maximum. A line-length error can occur after buffered read-ahead; the reader enters a terminal error state and offers no resumable-position promise. `consumed` is the total count confirmed by endpoint calls, including read-ahead. `line_number` is one-based and identifies the current logical line. For malformed text, `text_byte_offset` is the exact byte offset within returned-text content. Endpoint errors preserve `cause`; `progressKnown` is false only for an out-of-range endpoint count. The helper never closes or flushes the endpoint.

## Integration

The header uses `Buffer`, `Text`, `Read`, and the existing reader protocol from Core. Public declarations are guarded by `CX_CORE_BUILDING_MODULE` to support the owning Core module's exported prelude. The Core module owner should include this header in the module global fragment and export/import its declarations alongside the existing `cx::io` read facilities. No native wrapper or platform header is required.

The example `examples/core-lines/main.cpp` demonstrates a caller-owned `cx::fs::File` passed by lvalue reference. For a standard-library module build, provide `<cstddef>`, `<cstdint>`, `<expected>`, `<optional>`, `<span>`, `<string_view>`, `<array>`, `<concepts>`, `<ranges>`, `<type_traits>`, `<utility>`, `<compare>`, `<vector>`, `<string>`, and `<cstdio>` (plus `<cwchar>` on Windows for the existing FS interface).
