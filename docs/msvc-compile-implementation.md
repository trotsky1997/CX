# MSVC compile action implementation

`cx::msvc::compile_action(toolchain, unit)` builds a `cx-msvc-action/1` compile descriptor. It does not launch a process or write files. Paths in the action are absolute, normalized strings based on the unit working directory; `program` comes from `toolchain.tools.cl`, and `environment` is copied from the toolchain descriptor.

The implementation validates descriptor and required unit fields, selects `/TC` or `/TP`, and maps supported language standards. C accepts 11 and 17. C++ accepts 17 and 20, conditionally accepts 23 preview when the descriptor advertises it, and accepts an explicit `latest` request. It does not claim a C++29 mode or a strict-language guarantee.

This source currently emits the basic compiler command and declares the source and object. The contract's additional unit controls (defines, include paths, optimization, debug/PDB, exception and RTTI modes, runtime, raw options, and dependency file) are not yet applied; callers must not treat those fields as honored. The source has not been compiled or tested.
