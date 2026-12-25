# cx-test core API

`units.cpp` registers a function and a fixture through the public header, then
explicitly runs the registry twice. Each fixture repetition gets a newly
constructed object. The example prints its returned counts; the core runner
itself does not write output or parse command-line arguments.

Link the implementation component containing `support/cx/test/unit.cpp`, using
`support` as a public include directory. The core API uses C++20 standard-library
facilities and adds no testing framework or JSON dependency. Prefixed assertions
are available from `cx/test/unit.hpp`; `cx/test/short_macros.hpp` explicitly opts
into `CHECK`, `REQUIRE` and `SKIP` when those names are not already defined.

`../../docs/cx-test-core.md` describes registration, context and lifecycle
semantics. The existing `cx/test.hpp` scenario functions remain separate and can
coexist with this header.

This is a source example. It was not compiled or executed while adding it.

The same source is also registered as the native workspace package
`cx-test-core-example`. From the checkout:
`cx test --offline -p cx-test-core-example --json` performs two
repetitions per case by default, and the produced runner accepts normal
runner arguments such as `--list --format json`. Direct invocation
without arguments retains the original example's two repetitions and
human summary. This is the native route, not proof of CMake execution.
