# S40 G1 · Native TOML syntax for dependency and registry edits

The existing `edit_toml` entry point used by dependencies, registry and
review asks `manifest_edit::locate` for a section and byte ranges. This
private header isolates the actual syntax pass from the current JSON and
filesystem interface while CX still builds these providers as ordinary
translation units. It can move behind the parser module once that build
is admitted. The existing manifest reader checks application policy before
the edit and reparses the complete candidate against expected JSON before
it can be returned. The [semantic reader and editor](04A-s40-native-manifest-values.md)
now use the same Native parser for both checks.

The new pass consumes the whole counted source. It retains original byte
positions for dotted keys, explicit headers and inline tables. A nested
table owns its own header and assignments even when declarations from
other tables intervene. Implicit parents own no header and can receive a
scalar entry via a dotted assignment at the document root. Removing
that assignment then restores the original bytes. The only removed comments
inside a value are those belonging to that value. A leading BOM, trailing
comments, CRLF and unrelated declarations are retained. The existing inline
table policy still serializes the complete edited inline value.

The syntax fixture covers owner-independent offsets, Unicode, malformed
suffixes, duplicate keys, nested and repeated table headers and comments.
The separate integration fixture invokes the public production editing
function and checks the exact bytes returned and the application refusals.

## Verification

Run from the CX root with fresh output paths.

```sh
sh tests/s40_native_manifest_edit.sh /path/to/selected-sdk /tmp/new-edit-results

g++ -std=c++23 -ffunction-sections -fdata-sections -I src -I support \
    -isystem third_party/include tests/manifest_toml_edit.cpp src/toml.cpp \
    src/manifest_parse.cpp src/text_primitives.cpp src/native_toml_source.cpp \
    src/native_toml_lexer.cpp src/native_toml_scalar.cpp src/native_toml_tree.cpp \
    src/native_toml_parser_internal.cpp src/native_toml_value.cpp \
    src/native_toml_parser.cpp -Wl,--gc-sections -o /tmp/manifest-toml-edit
/tmp/manifest-toml-edit
```

The CP238 selected SDK compiled the actual private syntax helper through
its fixture and the seven parser providers as eight ordinary Native C++29
units. The eight dependency and diagnostic reports were complete and
accepted with zero diagnostics and no toml++ dependency. The internal
cxclinker accepted inputs and image. The 114816-byte executable passed
nine control groups under x86-64 translation in an isolated Ubuntu
26.04 container on the arm64 Lima VM.

On Linux arm64, GCC 15.2 built the public `edit_toml` integration fixture
and it passed eleven control groups. A separate comparison ran the old
and new editors over 435 tracked TOML files. For each file it tried a
scalar add, an object add and one removal for dependencies and for each
present registry, development or private dependency table. Of 1317
operations, 1121 produced identical bytes and 195 produced the same
dependency refusal. The one difference was a synthetic scalar add to the
implicit `registries` parent of `tests/fixtures/catalog-registry/project/cx.toml`.
The old edit targeted a child and failed its semantic check. The new
dotted assignment preserves both the existing child and the package.
The integration fixture checks this case on an implicit dependency parent
including byte-for-byte restoration after removal. Production registry
additions still use objects and retain their existing schema checks.

The CP238 comparison covered the JSON-dependent wrapper on the
maintenance build. The later installed SDK ran that wrapper natively.
Complete command, Strict and bootstrap generations remain open.

The December 31 third maintenance SDK reproduced the Linux x64 Native
manifest syntax test with installed headers and cxclinker. The run covered
eight translation units, 114,816-byte executable and exit status 0.
