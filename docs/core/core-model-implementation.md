# CX Core `Text` and `Path` Integration with `cx-model`

This increment delivers ROADMAP 18.7 integration between CX Core owning `cx::Text` / `cx::Path` and the existing C++23 `cx-model` library without making baseline `cxcore` depend on `cx-model` or `<cx/json.hpp>`.

## Architecture

1. **Reusable Leaf Codec Hook (`cx-model@0.2.0`)**
   - Stored in `cx-index/sources/cx-model-0-2-0` (`package.name = "cx-model"`, `version = "0.2.0"`, indexed via `source.project = "cx-model-0-2-0"`). Historical `cx-index/sources/cx-model` (`0.1.0`, digest `8bf8fea0ed442b92c166406bcff388cefa1fe1b863c2d4327ec6f8fc5022779a`) and `cxcore` `0.1.0`–`0.6.0` remain immutable.
   - Adds a minimal specialization point shared across `validate`/`validate_json`, `dump`/`dump_json`, `schema`/`schema_json`, and compile-time `valid_rules` checking:
     - Public `cx::model::leaf_context` wraps validation state so leaf codecs report structured issues (`error(code, reason, offset)`) and enforce Unicode scalar or item length rules (`check_text_length`, `check_item_length`) while automatically preserving nested field `loc`, optional `offset`, `max_errors`/`truncated`, `max_depth`, `max_items`, and non-echoing privacy.
     - Domain types opt in via ADL `cx_leaf_codec(std::type_identity<T>)` (matching `cx_fields` and `cx_validate`) or by specializing `cx::model::impl::leaf_codec<T>`.
     - A leaf codec provides `decode(const cx::json::value&, T&, cx::model::leaf_context&, const cx::model::rules&)`, `encode(const T&, cx::model::leaf_context&, const cx::model::rules&)`, `schema(const cx::model::rules&)`, and optional `static constexpr bool supports_length` / `supports_bounds`.
     - Dispatched after `std::optional<U>`, built-in primitives, sequences, and dictionaries so `std::optional<T>`, `std::vector<T>`, `std::array<T, N>`, `std::map<std::string, T>`, nested structs, and defaulted fields compose automatically.

2. **Core Bridge Header (`support/cx/core/model.hpp`)**
   - Includes `<cx/core/path.hpp>` (transitively `owned_text.hpp` and `text.hpp`) and `<cx/model.hpp>` for textual consumers.
   - Baseline `support/cx/core.hpp` does **not** include `model.hpp`.
   - Defines ADL leaf codecs for `cx::Text` and `cx::Path` inside `namespace cx`.

3. **Independent native package (`cxcore-model@0.2.0`)**
   - Four material files live in `cx-index/sources/cxcore-model-0-2-0`: the license,
     native manifest, module interface and an exact copy of the canonical bridge
     header. Its index source digest is `8195f6b111bbcf5fd9ce31da0cb43d8d834108e755a043e46d27070bef5ed4bc`.
   - Depends on the immutable `cxcore@0.6.0` and `cx-model@0.2.0` packages.
     It re-exports `cx.core`, `cx.model` and CXC's `cx.json` module. Core itself
     remains independent of Model and JSON.
   - The module imports these dependencies, then uses an `export extern "C++"`
     block for the bridge definitions. The declarations are attached to the
     global module under [the C++ module attachment rules](https://eel.is/c++draft/module.unit#7),
     preserving the identity of ordinary C++ header entities while exporting
     their names for argument-dependent lookup in importing Model templates.
   - `0.1.0` remains byte-for-byte unchanged with digest
     `406a246c7724ac1518bcbd57af97bba1093bd4592f1c4a40cf32eea8476dd9c0`.
     Its codec classes are attached to the named module; its focused evidence
     covers pure module consumption, not mixed header/module entity identity.
   - [`examples/core-model`](../../examples/core-model) is a real importing user
     project; `tests/core_model_package.py` records its offline add/lock/build/run.

## Semantics

### `cx::Text`
- **Decode**: Accepts only JSON strings (no number/boolean/null coercion even under `cx::model::typing::coerce`; non-strings fail with `string_type`). Validates strict RFC 3629 UTF-8 via `cx::Text::from_utf8` (reporting `cx.text.invalid_utf8` with byte `offset` on invalid programmatic `cx::json::value` strings) and checks `.length(min, max)` by Unicode scalar count (`code_points()`). Preserves embedded NUL (`\u0000`).
- **Encode**: Re-checks Unicode scalar length rules and serializes exact UTF-8 bytes (with `\u0000` escaped by `<cx/json.hpp>`).
- **Schema**: Emits `{"type": "string", "x-cx-type": "cx.Text"}` plus `minLength` / `maxLength` when configured.

### `cx::Path`
- **Decode**: Accepts only JSON strings (no coercion). Validates via `cx::Path::from_utf8`:
  - Embedded NUL fails with `cx.path.embedded_nul` and exact byte `offset` in the decoded UTF-8 string.
  - Invalid UTF-8 fails with `cx.path.invalid_utf8` and exact byte `offset`.
  - Length constraints (`.length(min, max)`) count Unicode scalars via `cx::TextView::check`.
- **Encode**: Calls `cx::Path::to_text()`. If the native path cannot be represented losslessly as UTF-8, reports a structured validation failure without replacing bytes:
  - Windows unpaired UTF-16 surrogates report `cx.path.invalid_encoding` with the UTF-16 code-unit `offset`.
  - POSIX non-UTF-8 raw bytes report `cx.path.invalid_utf8` with the byte `offset`.
  - Re-checks length rules on the resulting UTF-8 text.
- **Schema**: Emits `{"type": "string", "pattern": "^[^\\u0000]*$", "x-cx-type": "cx.Path"}`, optional `minLength`/`maxLength`, and preserves any field `.describe(...)`. Metadata separates runtime representation limits from unchecked filesystem properties so generated schemas cannot imply a filesystem authorization or containment guarantee:
  - `"x-cx-unexpressible"`: `native_utf8_lossless_encoding`, `platform_separator_and_lexical_semantics` (enforced/preserved by `cx::Path` at runtime, not statically expressible in JSON Schema).
  - `"x-cx-not-validated"`: `filesystem_existence`, `filesystem_containment` (never queried or enforced by `cx::Path` or `cx-model`; callers performing filesystem access must enforce containment and authorization separately).

### Privacy, Allocation, and Lifetime
- Error messages are static fixed strings with stable codes, field `loc`, and optional `offset`; offending input bytes or native path text are never echoed into `validation_error`.
- Model values (`cx::Text`, `cx::Path`, `cx::json::value`, `std::string`, `std::vector`, `std::map`) own their data and may allocate normally; standard allocation failures (`std::bad_alloc` / `std::length_error`) propagate normally rather than being converted into validation issues.
- Validated models do not borrow from the input JSON buffer.

## Example

```cpp
#include <cx/core/model.hpp>
#include <optional>

namespace m = cx::model;

struct Target {
    cx::Text label;
    cx::Path root;
    std::optional<cx::Path> output;

    static constexpr auto cx_fields() {
        return m::fields(
            m::field<&Target::label>("label").length(1, 32),
            m::field<&Target::root>("root").length(2, 16).describe("Workspace root path"),
            m::field<&Target::output>("output").defaulted());
    }
};

auto parsed = m::validate_json<Target>(
    R"({"label":"café","root":"src/小满","output":null})");
```

## Verification and Remaining Boundaries

- Verified on Windows (`windows-x64-gnu`) with private CXC in both ordinary C++23 and Strict C++23 (`-fcx-safety=strict -Wall -Wextra -Werror`) using ordinary `-I` include paths (`tests/core_model.cpp`, `CORE_MODEL_OK`), plus Python `jsonschema` Draft 2020-12 schema checks (`build/core-model/evidence.json` and `build/core-model/review.json`).
- The retained `cx --json index add` response (`format = "cx-index-edit/1"` in `build/core-model/index_add.json`) validates against the repository's `schema/automation.schema.json`.
- Linux `tests/core_model_interop.py` compiles a real textual-header consumer
  and importing consumer with the same C++29 Strict profile, links both with
  the `0.2.0` bridge and executes Text validation, dump and schema. Its explicit
  codec-class parameter catches mismatched C++ entity attachment at the ABI:
  the original named-module version fails to link this mixed call, whereas
  the global-attached version succeeds. Only three affected units are rebuilt;
  the exact SDK's hash-checked Core, Model and JSON providers are reused.
- Windows with the corrected private CXC frontend `85ab06a2` also passes the
  `0.2.0` package's actual offline add/lock, five-unit cold build and run, followed
  by the same mixed header/module three-unit build, link and execution. Both
  use the C++29 profile with authored code in Strict. This fixes the concrete
  COFF blocker below; the public preview SDK has not been replaced by this
  source increment.
- **Remaining boundaries**:
  - The package's explicit-descriptor module example passes offline add/lock,
    cold build and run on Linux with the fixed CXC `20dec47c` frontend. All five
    real translation units use the six C++29 profile flags. The Core, Model,
    bridge and application units use Strict; the SDK's existing `cx.json` unit
    keeps its compiler-selected SDK safety mode. The example checks
    validation, dump/schema, Unicode scalar length, and an embedded-NUL Path's
    exact field location and byte offset without textual Core/Model includes.
  - Windows frontend `38cde61b` compiles all five translation units with the same
    safety split, but the linker
    rejects duplicate definitions of the standard-library local static
    `std::__throw_bad_variant_access(unsigned int)::__reasons` in the bridge and
    importing application objects. The same issue occurs with a sixth `std`
    module unit. Windows execution is not accepted; no linker exemption or
    textual-header fallback is applied. This requires a separate CXC fix.
  - Automatic C++29 reflection descriptors (`TEST_REFLECTION`) are not exercised
    by this focused package increment.
  - The `#else` POSIX non-UTF-8 raw-byte `cx::Path` encoding negative in `tests/core_model.cpp` is guarded for coordinator Linux execution.
