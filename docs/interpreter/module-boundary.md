# Native module and standard-library import boundary

Interpret mode uses the actual native CXC syntax, semantic and LowIR pipeline.
The native frontend currently has no semantic module loader or BMI/export graph.
The hosted module build path and the SDK's `cx/std.cppm` cannot be substituted for
that missing native facility. Named-module interpretation and `import std` remain
explicitly unsupported.

Native `.cppm`, `.ixx`, `.mpp` and `.cxxm` sources now reach the real C++ frontend.
For a native application, `modules` / `moduleInterfaces` intent no longer fails
merely at the interpreter's old Boolean gate. Interface annotations must belong
to `native.sources` and have PUBLIC/PRIVATE scope. They create no semantic module
identity or compiled artifact by themselves.

CXC's ordinary namespace-declaration parser observes the actual preprocessed
tokens and reports the unsupported construct with its source location. The
`cxc.interpret.v1` error has `code: "unsupported"`, `phase: "module"`, a specific
`feature`, the real translation-unit path, the observed name and the frontend's
file/line/byte-column mapping. `module.identity` is null. Original diagnostics
remain in `rawDiagnostics`. Comments, inactive preprocessing branches, string
literals and ordinary local identifiers are not treated as imports by a source
text scan.

No `module`, `export` or `import` text is erased. Interpret mode does not start a
hosted BMI/mapper build or load a prebuilt module. A successful argument-only
CXC `--plan` describes lowering commands, not a successful semantic import; its
capabilities state the boundary. Native BMI/mapper flags are rejected.

Ordinary C/C++ translation units and explicit headers retain their existing
meaning and symbol identities. The CXC workspace's `cxc-interpreter-packet`
member is a complete example of that available route: two C translation units
consume `<cx/interpreter_io.h>`, parse an explicit local packet through owning
memory streams, and optionally read bounded caller stdin. It does not claim ISO
module support or a native machine-code link for interpreter-only imports.

Project/driver/parser test sources cover both structured module rejection and
the normal interpreted application. No build or test execution was performed.
