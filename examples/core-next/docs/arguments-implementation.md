# `cx::app` command-line arguments

`<cx/app/arguments.hpp>` declares a schema-driven, owning parser:

```cpp
Result<ParsedArguments, ArgumentError>
parse_arguments(std::span<const ArgumentOption> specification,
                std::span<const std::string_view> arguments);
```

`ArgumentOption` has `name` (without dashes), optional `short_name`,
`ArgumentMode::{flag,value}`, and `Repetition::{reject,last,append}`. Long options
accept `--name=value` and `--name value`; short aliases accept `-x value`.
Short clusters and attached short values are unsupported. `--` ends option
parsing, after which all inputs are positionals. The input span excludes
`argv[0]`.

The parser checks the entire specification before reading arguments. Names must
be nonempty ASCII alphanumeric/hyphen names, begin with an alphanumeric, and be
unique; short aliases must be unique ASCII alphanumerics. Flags cannot use
`append`. Flag presence has one empty `Text` value. `reject` errors on a second
occurrence, `last` replaces the prior value, and `append` retains each value.
Positionals are retained in order.

`ParsedArguments::find(long_name)` returns a pointer to the owned values, or
null when absent. `positionals()` returns an lvalue-only const reference. Both
returned values remain owned by `ParsedArguments`. `ArgumentError` exposes a
stable `ArgumentErrorReason`, zero-based index in the supplied argument span,
and an optional byte offset. It never retains or reports raw input values.
Arguments and option values are checked for embedded NUL and strict UTF-8,
then copied as `Text`. Allocation failures follow normal Core behavior and are
not translated into `ArgumentError`.

This facility performs no environment lookup, shell expansion, or native
operation. Module units should provide `<cx/core/owned_text.hpp>`, `<cstddef>`,
`<cstdint>`, `<expected>`, `<optional>`, `<span>`, `<string>`, `<string_view>`, and
`<vector>`, and include the public header with `CX_APP_BUILDING_MODULE` defined.

