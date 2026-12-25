# Compiler execution device

`cx build`, `cx check` and the compiled `cx run` path consume an explicit compiler
execution device from `--compile-device cpu|gpu|auto` or the selected package's
`[toolchain].compile-device`. Target and conditional overlays are applied before
selection. A CLI value takes precedence over manifest device preferences.

```toml
[toolchain]
compiler = "cxc"
compile-device = "auto"
```

```text
cx project plan --json --compile-device auto
cx build --compile-device gpu
cx check --compile-device cpu
cx run --compile-device auto
```

The device controls compilation. CXC's current native GPU stage performs byte
classification; this option does not mean that generated programs run on the GPU
or that every compiler stage is accelerated. CUDA program compilation remains a
separate declared NVCC path.

| Request | Actual compiler policy |
| --- | --- |
| Unset | Keep historical compiler and backend selection; add no device flags. |
| `cpu` with CXC | Pass `--compile-device=cpu` and retain the existing backend choice. |
| `gpu` with CXC | Select `--backend=native --compile-device=gpu`; unsupported combinations fail explicitly. |
| `auto` with CXC | Select native `auto` when unconstrained. Use hosted CPU when an existing requirement needs that path. |
| `cpu` or `auto` with GCC, Clang or MSVC | Keep that compiler's CPU path and pass no CXC-only flags. |
| `gpu` with GCC, Clang or MSVC | Return an explicit unsupported-device error. |

An explicit GPU request selects CXC when no compiler was declared. Existing
compiler pins still apply. CXC Strict/verified semantic safety, hosted reflection,
contracts or experimental proposal support, non-auto runtime selection, existing
instrumentation and the installed cross-compiler paths constrain `auto` to the
hosted CPU backend. The report includes the concrete reasons and package owners.
An explicit GPU request against such a requirement returns an error. It does not
replace a required safety or runtime policy.

Packages sharing one compiler must agree on a manifest device preference. A
conflict names both packages and their requested devices; an explicit CLI choice
can select their device preference together. Cross-target builds keep separate
target and host-tool compiler scopes. Host tools receive their own selected
device without inheriting target runtime flags. Child build, check, run, lock and
other forwarded compiler commands retain an explicit CLI request.

The normal `cx project plan --json` entry reports `compileDevice.requested`, `selected`,
`backend` and `reason`. It does not execute a compiler or query GPU availability.
Compiler action reports retain the same selection. Availability and any native
`auto` CPU fallback are reported by the actual CXC driver when the action runs.
Selection does not promise that the native frontend can compile every C++
program; its real diagnostics remain the result of an unsupported source or
stage. The route does not silently retry an explicit GPU request using hosted
compilation.

MSVC plans report CPU selection and keep their existing `cl` actions, Cpp2
translation and CXC Strict preconditions. `cx run --mode interpret` uses its
existing CPU LowIR entry: an explicit `cpu` is passed to native lowering, while
`gpu` and `auto` return a configuration error for this entry. The scalar REPL
does not have a compilation execution-device stage.

`examples/compile-device` contains a single-source native package. Pure policy
and normal invocation test sources are in `tests/compile_device.cpp` and
`tests/compile_device_cli.py`. The latter requires an explicit local CX executable
and its host target for future read-only plan cases. These additions were written
without compiling, executing programs or running tests.

### Native compile facts

With a supported native CXC source set, cx check --compile-device auto --compile-facts --json and cx build --compile-device auto --compile-facts --json include each collected translation unit's actual LowIR advisory report. The default requested device with --compile-facts is CPU. The run also writes the cx-compile-facts/1 document in the project's artifacts area and reports its location. Explicit cx lint --compile-facts uses the normal check report and feeds the source-bound observations to CXLINT. CXLSP accepts this combined document through the existing cx/updateCxcFacts import with current document text and version.

The report describes native pre-optimization LowIR and retains unsupported/error stage states. The hosted C++ Strict frontend continues to enforce the language's safety rules; projects that require that frontend receive a concrete backend-selection diagnostic when requesting the native fact report.

