# CX Core Model-Backed Configuration File API

`support/cx/config.hpp` provides the optional model-backed JSON configuration
file helpers for ROADMAP 18.7: `cx::load_config` and `cx::save_config_atomic`.

The header is intentionally independent from `support/cx/core.hpp` and
`support/cx/app.hpp` (`process.hpp`, `environment.hpp`, `arguments.hpp`), so
ordinary Core, process, and environment consumers do not inherit `cx-model`,
`<cx/json.hpp>`, or `cx::fs` dependencies.

## Exact Public API

```cpp
namespace cx {

enum class ConfigLoadErrorCode : std::uint8_t {
    content_error,
    validation_error,
};

enum class ConfigLoadOperation : std::uint8_t {
    read_text,
    validate_json,
};

class ConfigLoadError {
  public:
    ConfigLoadError() = delete;

    static ConfigLoadError content_failure(fs::ContentError error) noexcept;
    static ConfigLoadError validation_failure(model::validation_error error) noexcept;

    constexpr ConfigLoadErrorCode kind() const noexcept;
    constexpr ConfigLoadOperation operation_id() const noexcept;
    constexpr std::string_view domain() const noexcept;
    constexpr std::string_view code() const noexcept;
    constexpr std::string_view operation() const noexcept;
    constexpr const fs::ContentError *content_error() const noexcept;
    constexpr const model::validation_error *validation_error() const noexcept;
};

enum class ConfigSaveErrorCode : std::uint8_t {
    validation_error,
    invalid_text,
    write_error,
};

enum class ConfigSaveOperation : std::uint8_t {
    dump_json,
    check_text,
    write_atomic,
};

class ConfigSaveError {
  public:
    ConfigSaveError() = delete;

    static ConfigSaveError validation_failure(model::validation_error error) noexcept;
    static ConfigSaveError text_failure(TextError error) noexcept;
    static ConfigSaveError write_failure(fs::AtomicWriteError error) noexcept;

    constexpr ConfigSaveErrorCode kind() const noexcept;
    constexpr ConfigSaveOperation operation_id() const noexcept;
    constexpr std::string_view domain() const noexcept;
    constexpr std::string_view code() const noexcept;
    constexpr std::string_view operation() const noexcept;
    constexpr const model::validation_error *validation_error() const noexcept;
    constexpr const TextError *text_error() const noexcept;
    constexpr const fs::AtomicWriteError *write_error() const noexcept;
};

template <class Model>
Result<Model, ConfigLoadError>
load_config(const fs::FileRef &source, io::ReadOptions options = {});

template <class Model>
Result<fs::AtomicWriteReport, ConfigSaveError>
save_config_atomic(const Path &target, const Model &value);

} // namespace cx
```

## Load Behavior (`load_config`)

1. Calls `source.text(options)` (`cx::fs::FileRef::text`), which opens a fresh
   `cx::fs::File`, performs a bounded synchronous read via `cx::io::read_text`
   (default `cx::io::default_read_max_bytes` = 16 MiB), validates strict RFC
   3629 UTF-8, and explicitly closes the file before returning.
   - Any open, read, UTF-8, limit, or close failure is returned as
     `ConfigLoadError` with `kind() == ConfigLoadErrorCode::content_error`,
     `code() == "cx.config.load_content_failed"`, and `content_error()`
     retaining the full `cx::fs::ContentError`.
2. Sets `cx::model::options::max_bytes = options.max_bytes` and calls
   `cx::model::validate_json<Model>(text->utf8(), model_options)` so the
   caller's `io::ReadOptions::max_bytes` is the single byte bound across file
   reading and JSON validation.
   - Any JSON parse error or field/record validation error is returned as
     `ConfigLoadError` with `kind() == ConfigLoadErrorCode::validation_error`,
     `code() == "cx.config.load_validation_failed"`, and `validation_error()`
     retaining the full ordered `cx::model::validation_error` (`errors` vector
     and `truncated` flag).
3. The local `cx::Text` buffer is destroyed before `load_config` returns; the
   decoded `Model` owns its fields (`cx::Text`, `cx::Path`, etc.) and neither
   `Model` nor `ConfigLoadError` echoes or borrows raw file input.

## Save Behavior (`save_config_atomic`)

1. Calls `cx::model::dump_json<Model>(value)` to validate and serialize `value`
   into JSON text.
   - Any field/record validation failure, encoding failure (such as a non-UTF-8
     `cx::Path`), or serialized size limit failure (`output_too_large`) is
     returned as `ConfigSaveError` with
     `kind() == ConfigSaveErrorCode::validation_error` and
     `validation_error()` retaining the `cx::model::validation_error`.
2. Checks UTF-8 invariants of the serialized string with `cx::TextView::check`
   before opening any staging file.
   - Any UTF-8 error (for example from a custom leaf codec) is returned with
     `kind() == ConfigSaveErrorCode::invalid_text` and `text_error()` retaining
     the `cx::TextError`.
3. Calls `cx::fs::write_atomic(target, *checked_text)`.
   - On success, returns `cx::fs::AtomicWriteReport` (`committed() == true`,
     `accepted_bytes()`).
   - On failure, returns `ConfigSaveError` with
     `kind() == ConfigSaveErrorCode::write_error` and `write_error()`
     retaining the `cx::fs::AtomicWriteError` (preserving staging open, write,
     flush, close, atomic replacement `commit`, and cleanup causes).

## Allocation Exception Policy

Neither `load_config` nor `save_config_atomic` is `noexcept`. Standard
allocation failures (`std::bad_alloc`, `std::length_error`) from `cx::Buffer`,
`cx::Text`, `cx::Path` native conversions, `cx::json::value`, `std::string`,
`std::vector`, or `std::map` propagate normally rather than being caught and
translated into `ConfigLoadError` or `ConfigSaveError`.

During `source.text(options)`, a local `cx::fs::File` destructor closes the
stream if an allocation exception unwinds out of `io::read_text`. During
`save_config_atomic`, `cx::model::dump_json` runs before any staging file is
created; if an allocation exception occurs later inside `cx::fs::write_atomic`,
standard stack unwinding closes any open local `File` handle, though staging
file removal is not guaranteed on `std::bad_alloc`.

## Source-Package, Module, and Native Dependencies

`support/cx/config.hpp` is header-only and introduces **no** platform headers
and **no** new native wrappers.

### Textual Header Consumers

When `CX_CONFIG_BUILDING_MODULE` is not defined, `support/cx/config.hpp`
includes:

- `<cx/core/model.hpp>` (`support/cx/core/model.hpp`, which brings
  `<cx/core/path.hpp>`, `<cx/model.hpp>`, `<cx/json.hpp>`, and the `cx::Text` /
  `cx::Path` ADL leaf codecs)
- `<cx/fs/ref.hpp>` (`support/cx/fs/ref.hpp`)
- `<cx/fs/atomic.hpp>` (`support/cx/fs/atomic.hpp`, whose native replace/remove/PID
  calls live out-of-line in `support/cx/fs/atomic_native.ipp` and are linked
  via `support/cx/fs/atomic_native.cpp`)
- Standard headers: `<cstddef>`, `<cstdint>`, `<expected>`, `<optional>`,
  `<string>`, `<string_view>`, `<utility>`, `<variant>`

### Module / Bridge Package Integration

When `CX_CONFIG_BUILDING_MODULE` is defined, `support/cx/config.hpp` skips all
textual `#include` directives. The parent-owned bridge module unit (e.g.
`cx.config`) must:

1. Include the required standard headers in its global module fragment:
   `<cstddef>`, `<cstdint>`, `<expected>`, `<optional>`, `<string>`,
   `<string_view>`, `<utility>`, `<variant>`.
2. Import:
   - `cx.core.model` (currently exported by `cxcore-model@0.4.0`, which depends
     on `cxcore@0.8.0` and `cx-model@0.2.0` and `export import`s `cx.core`,
     `cx.model`, and `cx.json`, plus the `cx::Text` and `cx::Path` ADL codecs)
   - `cx.fs` (requiring the workspace `support/cx/fs.cppm` / `support/cx/fs.hpp`
     surface exposing `cx/fs/ref.hpp` and `cx/fs/atomic.hpp` alongside the
     `atomic_native.ipp` backend; note that immutable
     `cx-index/sources/cxcore-fs-0-3-0` only exported `cx/fs/file.hpp`)
3. Wrap the header inclusion in `export extern "C++"` to preserve global-module
   entity attachment:

```cpp
#define CX_CONFIG_BUILDING_MODULE 1
export extern "C++" {
#include "cx/config.hpp"
}
#undef CX_CONFIG_BUILDING_MODULE
```

## Example

[`examples/core-config/main.cpp`](../../examples/core-config/main.cpp) defines
an `AppConfig` struct with `cx::Text` and `cx::Path` fields using
`cx::model::fields` / `cx::model::field` descriptors and calls
`cx::save_config_atomic` followed by `cx::load_config`.

## Verification Status

This implementation is explicitly untested. No tests, builds, compiles, or
validation commands were run for this increment.
