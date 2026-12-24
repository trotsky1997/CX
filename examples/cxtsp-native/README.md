# CPP / CPP2 native type service examples

The two manifests select real CXC native projects. They have not been built.
Open either source in an editor connected to `cx tsp --root <workspace>` or
the optional standalone `cxtsp`. Import an explicitly generated local CXC
editor report using `cx/updateCxcFacts` with the exact current document text,
version, and snapshot; query computed/declared/expected types at the compiler's
reported points. No prefilled fixture is presented as compiled evidence.

For CPP2, include the actual generated C++ document and the actual exact
Cppfront source-map segments in the normalized provider facts. CXTSP requires
both original and generated current buffers. With no matching material the
query returns null, retaining the original CPP2 location and source ownership.

`packages/cxtsp/cx.toml` is the optional native standalone application package.
It builds the same explicit service source set with `cxtsp_main.cpp` as its sole
entry point. The CMake `cxtsp` target installs to `bin` in component `EditorTools`.
This does not imply an already-built executable or a sealed SDK installation.
