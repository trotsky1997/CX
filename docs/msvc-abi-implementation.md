# MSVC ABI profile

`cx::msvc::abi_profile(request)` builds a deterministic `cx-msvc-abi/1` descriptor from project declarations. It does not open library or object files. Its compatibility section records observations and explicitly reports `binaryInspected: false` and `abiProven: false`.

## Request shape

```json
{
  "target": "x64",
  "family": "msvc",
  "toolsetVersion": "14.40.33807",
  "runtime": "MD",
  "debug": false,
  "exceptions": true,
  "rtti": true,
  "packages": [
    {"name": "widget", "libraryKind": "static", "path": "widget.lib"},
    {
      "name": "plugin-api",
      "libraryKind": "import",
      "crossesDllBoundary": true,
      "usesStlAcrossBoundary": false,
      "sharesAllocatorState": false,
      "passesExceptionObjects": false,
      "boundaryContract": "C interface; caller owns buffers"
    }
  ]
}
```

Supported targets are `x64`, `x86`, and `arm64`; families are `msvc`, `clang-cl`, and `cxc-msvc`; runtimes are `MD`, `MDd`, `MT`, and `MTd`. `debug` defaults from the runtime suffix and must agree with it when supplied. CRT is derived from the runtime (`MD*` means dynamic, `MT*` means static). The profile includes the declared exception and RTTI settings.

Each package requires a unique non-empty name and a `libraryKind`: `static`, `import`, `header-only`, or `object`. The kind is an explicit declaration; a `.lib` suffix is never used to distinguish a static archive from an import library. Package paths are optional metadata and are not accessed.

Packages may declare `crossesDllBoundary` and the three C++ boundary flags shown above. Setting a C++ boundary flag without declaring a DLL crossing is rejected. A crossing without a non-empty `boundaryContract` produces a warning and marks the contract as required. STL, allocator state, and exception objects crossing the boundary also produce a compatibility warning.

The stable declared ABI tuple consists of target, family, toolset version, runtime, debug mode, CRT linkage, exceptions, and RTTI. No hash is calculated. The `cxc-msvc` family declaration receives an observation that compatibility has not been established; the profile does not infer MSVC compatibility from that label.

## Errors and limits

Invalid shapes, unsupported values, duplicate package names, and conflicting debug/runtime declarations fail with the `invalid-abi-profile` error code. Compatibility observations are based only on input declarations. They are not binary inspection, ABI proof, or a guarantee that separately built components can safely exchange C++ objects.