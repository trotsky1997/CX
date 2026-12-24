# CXFMT

CXFMT supplies CX's default source and TOML formatting library and the standalone
`cxfmt` component. Formatting uses local source text and configuration; its
default path does not discover or launch a compiler or an external formatter.

## Commands

```console
cx fmt
cx fmt --workspace --check
cx fmt src/example.cpp --diff
cx fmt src/example.cpp --edits
cx fmt src/example.cpp --start-byte 40 --end-byte 120 --edits
cx fmt --config .cxfmt.toml --generated
cx fmt src/example.cpp --backend clang-format

cxfmt src/example.cpp
cxfmt src/example.cpp --write
cxfmt --language cpp2 --json
cxfmt src/example.cpp --check --json
cxfmt --capabilities
```

`cx fmt` keeps its existing default write behavior. `--write` is an explicit
synonym; `--check`, `--diff` and `--edits` select previews. Combining `--write`
with a preview is an argument error. Check returns 1 for a formatting difference;
frontend/configuration errors return 2. A frontend error in any selected file
prevents the project command from writing the batch. Existing stale-file guards
and rollback behavior remain on the project write path.

Standalone `cxfmt` reads one named file or stdin. It writes formatted text to
stdout by default and rewrites a named file only with `--write`. File replacement
uses a same-directory temporary file. `--language c|cpp|cpp2|toml` selects stdin's
frontend or overrides the named file's extension. `--json` and `--edits` return
`cxfmt/1` reports; `--capabilities` returns the actual frontend scope.

The explicit `clang-format` compatibility backend is available through
`cx fmt --backend clang-format`. It formats C/C++ through that external tool and
keeps TOML on CXFMT. Cpp2 and confined byte-range edits are CXFMT features; an
unsupported compatibility request receives an error instead of silently skipping
the file. The external tool must be installed separately.

## Configuration and file selection

The project command reads `.cxfmt.toml` from the workspace root, or the file named
by `--config`. Standalone `cxfmt` reads that file from its current directory when
present. The parser reports unknown fields and unsupported settings.

```toml
exclude = ["tests/fixtures/**", "vendor/**", "work/**"]
generated = false

[style]
indent-width = 4
continuation-indent = 4
column-limit = 100
maximum-blank-lines = 1
use-tabs = false
break-blocks = true
final-newline = true
newline = "preserve" # preserve, lf, crlf
include-order = "preserve"
preserve-uppercase-macros = true
macros = ["Declare", "Stringify"]
```

Indent width supports 1–16 columns, continuation indent 0–32, column limit
20–1000 and maximum blank lines 0–4. Width is a soft limit: eligible comma
boundaries can wrap, while literals, comments, directives and opaque macro calls
retain their spelling. Tabs use indent width as their tab stop. Include order is
preserved; sorting requests are explicitly unsupported in this stage.

Explicit file arguments select those workspace files. Otherwise the project
command selects the package or workspace's manifests, declared native source
sets and supported files under `src`, `include`, `tests`, `benches`, `fuzz` and
`examples`. C, C++ headers, module units, `.cpp2`, `.h2` and TOML are included.
Generated declarations that do not exist yet are reported as skipped.

The project selection policy skips generated/external directories such as
`.cx`, `build`, `CMakeFiles`, `_deps`, `vendor`, `third_party` and `cx-generated`,
plus known generated outputs. `--generated` or `generated = true` enables those
existing files. Configuration exclusions still apply. Patterns use `/` path
separators with `*`, `?` and `**` globs. The standalone formatter's named input
is an explicit selection; project exclusions are applied by `cx fmt`.

## Frontend scope

C/C++ and Cpp2 currently use CXFMT's own source lexer and a conservative layout
policy. The lexer supplies byte spans for words, numbers, punctuation, comments,
directives and literals. Layout handles indentation, block/statement breaks,
control parentheses, ordinary operator spacing, basic template delimiters,
Cpp2 declaration/trailing-return spacing, continuation lines and blank lines.
Module keywords, attributes, CXC extension identifiers and supported modern
operator spellings remain source tokens. The reported `lexical-layout` scope now carries language-specific `frontendFeatures` in `cxfmt --capabilities`: C/C++ template arguments, module imports, requires groups, contract and ordinary operator layout; Cpp2 declarations, function parameter modes, trailing returns, module/import statements, pre/post contracts and source-range edits in the original .cpp2/.h2 files. Complex unrecognized Cpp2 constructs retain conservative lexical layout. Full C++23/26/29 and full Cpp2 semantic parsing remain beyond this scope.

Formatting edits replace whitespace gaps between source-owned tokens. Comment
contents, literal quoting/escapes, raw string delimiters/bodies, numeric spelling
and UTF-8 bytes remain intact. Logical preprocessing directives include their
backslash continuations. Top-level replacement spelling is retained; supported nested conditional directives and their simple continuation indent can be normalized without rewriting tokens. Known macro invocations are opaque:
uppercase names are preserved by default, and `style.macros` adds mixed-case
names. This matters for stringified macro arguments. A source-only formatter
does not resolve every macro introduced through headers; configure such macro
names when their argument spelling carries semantics.

`// cxfmt: off` / `// cxfmt: on`, and their TOML `#` equivalents, preserve
whitespace in the marked token spans. Directives and protected literal contents
take priority over newline and width policies. Pointer/reference spacing remains
conservative where lexical facts alone cannot distinguish declarations and
expressions. Conditional preprocessing layouts do not claim complete branch
syntax checking.

The TOML frontend uses the existing vendored TOML 1.0 parser for source diagnostics
and CXFMT's literal-preserving layout. It formats assignments, commas, inline
tables, table headers and multiline array indentation without serializing a DOM.
Comments, table order, quote choices, integer grouping and multiline literal
contents remain source-owned. The existing internal `format_toml` API now calls
this same frontend. Cap’n Proto IDL has a separate lexical-layout frontend; JSON retains source tokens, and Markdown formats supported fenced code bodies.

## Library, ranges and positions

`src/cxfmt.hpp` is independent of CX's project/CLI types. Its public API includes:

```cpp
cx::fmt::Result format(std::string_view source,
                       cx::fmt::Language language,
                       const cx::fmt::Style& style = {},
                       std::optional<cx::fmt::ByteRange> range = std::nullopt);
cx::fmt::Configuration parse_config(std::string_view text);
std::string apply_edits(std::string_view source,
                        const std::vector<cx::fmt::Edit>& edits);
std::size_t map_offset(std::size_t old_offset,
                       const std::vector<cx::fmt::Edit>& edits,
                       cx::fmt::Bias bias = cx::fmt::Bias::right);
```

Results contain formatted text, ordered disjoint replacement edits, diagnostics
and an optional effective range. Ranges are half-open UTF-8 byte offsets. A
requested range expands to complete physical lines, then only edits inside that
effective range are retained. An insertion at the next unselected line's start
is excluded. Whole-file lexing retains indentation context and still reports
unterminated lexical constructs outside the requested region.

`apply_edits` rejects overlapping, unordered, out-of-bounds or split-UTF-8 ranges.
`map_offset` maps source offsets through edits and gives an explicit left/right
choice at replaced or inserted text. Diagnostic `line` and `column` are 1-based
Unicode-code-point positions; edit ranges are always UTF-8 bytes. A CXLSP adapter
must convert these byte offsets through its document line index to the negotiated
LSP position encoding. Code-point columns must not be used directly as UTF-16
LSP columns.

`CXFMT001`–`005` cover size/UTF-8/style/range/layout errors; `101`–`104` cover
unterminated comments, raw/ordinary literals and delimiter errors; `201`–`202`
cover TOML/configuration errors; `300`–`301` cover command/compatibility errors.
UTF-8 BOMs and source newline style are preserved by default. Sources are bounded
to 32 MiB. Error results retain the input and contain no applicable edits.

## Test source and remaining integration

`tests/cxfmt_unit.cpp` exercises fixed formatted text, idempotence, C/C++/Cpp2,
templates and control layout, macros/comments/raw and numeric literals, TOML
multiline literals/arrays, CRLF/tabs/width, range isolation, edit application and
mapping, UTF-8 and diagnostic/configuration errors. It links only the three
formatter implementation files and the existing TOML header dependency.

`tests/cxfmt_cli.py` and `tests/fixtures/cxfmt/` exercise default owned-engine
selection with no external formatter on `PATH`, write/check/diff/edit modes,
project selection, generated files, errors blocking writes and standalone stdin
and capability reports. These are test source files; no suite or compiler was
executed during this implementation.

CXLSP range/formatting consumption, lint-fix formatting and full semantic
frontend integration remain separate integration work. The current public
result/edit API is ready for those callers; they are not reported as completed
merely because an interface exists. Native package/source-list, executable
installation and optional test-target wiring are handled by the parent task.
