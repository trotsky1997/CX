# S40 G1 · Exact size_t argument destinations

The CXTSP `--read-only-connections` option borrows a `std::size_t`. Darwin
uses distinct C++ types for this count and `std::uint64_t`, even though both
are 64 bits on arm64. An exact size-only constructor binds the existing
lvalue without changing its type. Existing non-template overloads retain
their tags where size_t is an alias. Only the matching tag can recover the
pointer, and the binding still owns no storage.

Unsigned assignment parses directly into a temporary of the destination
type. The parser checks the declared positive and range rules before writing,
including negative declaration bounds and counts above the signed range.
No new limit is attached to the CXTSP declaration. The CLI keeps its UINT
metadata and status 105 for an invalid unsigned argument.

The production parser regression in `tests/cli_destinations.cpp` binds the
actual Options member. It checks exact tags, maximum count, overflow, negative
and malformed input, explicit bounds, and no mutation on failure.

## Verification

On Apple Clang 21 (macOS arm64, distinct types) and GCC 15 (Linux arm64,
alias), the actual `src/main.cpp` passed the C++23 syntax check. Both builds
of the production parser fixture below exited 0 with assertions enabled.

```sh
set -e
work="$(mktemp -d)"
set -- -std=c++23 -Isrc -Isupport -Iexamples/core-next/compat -Ithird_party/include \
    -DCX_HAS_IPC=1 -DCX_WITH_TENSOR=1 -DCX_EMBED_SCHEMA '-DCX_VERSION="0.1.0-dev"' \
    -DNOMINMAX -DWIN32_LEAN_AND_MEAN
"${CXX:-c++}" "$@" -fsyntax-only src/main.cpp
"${CXX:-c++}" "$@" tests/cli_destinations.cpp src/arguments.cpp src/path_conversion.cpp \
    -o "$work/cli-destinations"
"$work/cli-destinations"
```

A separate Linux x86-64 check under Rosetta used CP238's original selected
runtime. `tests/s40_native_cli_destination.cpp` compiled with ordinary Native
C++23 and accepted dependency and typed facts, linked with cxclinker and
exited 42. The null-pointer and unsupported float fixtures were both rejected
at semantic analysis without producing objects. This check covers the direct
binding, without a full Native CLI build or Strict proof.
