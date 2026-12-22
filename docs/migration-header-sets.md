# CMake header file sets

CX statically lowers `target_sources(target PRIVATE|PUBLIC|INTERFACE FILE_SET name
[TYPE HEADERS] [BASE_DIRS ...] [FILES ...])`. It does not run CMake, Ninja or a
shell. The runnable [example](../examples/migration/cmake-header-sets/CMakeLists.txt)
contains a static library, a consuming application, private implementation
headers, consumer-only headers and a pure `configure_file` output.

The built-in `HEADERS` set infers its type. Custom names require `TYPE HEADERS`
on their first declaration. CX retains each set across later declarations and
uses the first declaration's source directory when `BASE_DIRS` is omitted.
Relative `FILES` entries belong to the directory of their declaration; a file
entry beginning with a supported generator expression is resolved from the
target's source directory after evaluation. Set names and the read-only
`HEADER_SETS`, `INTERFACE_HEADER_SETS`, `HEADER_SET[_name]` and
`HEADER_DIRS[_name]` query properties follow the supported declaration model.

Base directories cannot contain one another, including across declarations.
Every active file must belong to a base directory, remain within the declared
source tree and pass CX's existing path and symlink checks. Supported pure
configured files are also permitted. Their virtual binary directories and
auxiliary paths remain consistent when the static Debug/Release graphs require
separate generated trees.

`PRIVATE` and `PUBLIC` bases apply to the target's compilation. `PUBLIC` and
`INTERFACE` bases propagate to consumers; private bases do not. Header files
remain auxiliary inputs with named, scoped, source-located records in IR
`targets[].uses`. They never become `SOURCES` or `INTERFACE_SOURCES` merely by
being in a file set. `HEADER_FILE_ONLY` also suppresses compilation if a header
with a `.cpp` suffix occurs in that target's ordinary source list. Auxiliary
inputs are copied into the exported candidate, including unusual suffixes.
File-set header-only marking belongs to the target's CMake directory. The
example's independent root-directory `scope_probe` still compiles the same
`.cpp` file that is header-only in the library's directory.

Run the example without an upstream interpreter:

```sh
cd examples/migration/cmake-header-sets
cx migrate cmake --config Release --out /tmp/header-sets-candidate --json
cx migrate verify /tmp/header-sets-candidate --allow-build --allow-tests --json
cd /tmp/header-sets-candidate
cx run --package app --release --offline --json
```

Use an explicit `--config` for exporting sets whose auxiliary input paths differ
between configurations. CX can show both static graphs, while the existing
exporter rejects incompatible cross-configuration auxiliary metadata.

For compiled named modules, see [CXX_MODULES](migration-cxx-modules.md).
SOURCES and SYCL file sets, imported-target file-set mutation, changes of a set's visibility
across declarations, direct mutation of computed header-set properties and
installation/export-set semantics require an explicit adapter or further
frontend support. An interface library accepts only `INTERFACE` file sets.
Unsupported declarations produce `migration-file-set` diagnostics; CX does not
execute a producer or silently lower them as ordinary sources.

The scope and default directory rules are documented by CMake's
[target_sources reference](https://cmake.org/cmake/help/latest/command/target_sources.html)
and [file sets manual](https://cmake.org/cmake/help/latest/manual/cmake-buildsystem.7.html#file-sets).
The focused [test](../tests/migration_header_sets.py) validates the IR, schema,
standalone candidate compilation and execution, and explicit rejection of
unsupported types, invalid interface scope, nested bases and non-member files.
