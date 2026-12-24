# Text algorithms implementation

`support/cx/core/text_algorithms.hpp` adds allocation-free UTF-8 text helpers over checked `cx::TextView`. Include guards the header body with `CX_CORE_BUILDING_MODULE`; the core module build must expose the declarations while building that module. No platform or native APIs are used.

Public signatures:

```cpp
constexpr bool starts_with(TextView text, TextView prefix) noexcept;
constexpr bool ends_with(TextView text, TextView suffix) noexcept;
constexpr std::optional<std::size_t> find(TextView text, TextView needle) noexcept;
constexpr bool contains(TextView text, TextView needle) noexcept;
constexpr TextView trim_ascii(TextView text) noexcept;

struct SplitOptions {
    std::size_t max_parts = static_cast<std::size_t>(-1);
    bool keep_empty = true;
};
enum class TextSplitError { empty_delimiter };
constexpr Result<TextSplit, TextSplitError>
split(TextView input, TextView nonempty_delimiter, SplitOptions options = {}) noexcept;
```

`find` returns a byte offset, not a code point index, and checks candidate slices through `TextView::slice_bytes`; empty needle returns offset zero. `trim_ascii` removes space and bytes tab through carriage return only. No normalization or regex matching is performed.

`TextSplit` is a cursor over borrowed source and delimiter views. Repeated `next()` returns `std::optional<TextView>`; `nullopt` ends iteration. `max_parts == 0` yields no parts. Once the requested number of nonempty/kept parts has been emitted, the last returned piece is the entire unsplit remainder, including any delimiters. With `keep_empty == false`, empty fields are skipped and do not consume the output part limit. Empty delimiters return `std::unexpected(TextSplitError::empty_delimiter)`. The input and delimiter storage must stay alive and unmodified for the lifetime of the split cursor and returned views.

There are deleted overloads for temporary `std::string`, `const std::string`, and `std::string_view` inputs to prevent obvious dangling use. Callers should pass an already checked `TextView` tied to stable storage. Header dependencies are `text.hpp`, `<cstddef>`, `<optional>`, `<string>`, and `<string_view>`; the core module interface needs standard declarations for `std::optional`, `std::string`, and `std::string_view` (plus the existing `TextView`/`Result` dependencies).
