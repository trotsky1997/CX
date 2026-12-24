# Local MSVC link, runtime and debug materials

The normal MSVC project path consumes explicit `native.msvc.import-library`,
`definition-file`, `pdb` and `exp` declarations. A DLL import library is a real
`/IMPLIB` output; exports or a `.def` file still determine whether LINK produces
it. A declared EXP output must share the import library basename and requires
exports. A PDB requires debug linking. These files stay in the normal action
outputs and failed or missing outputs preserve the build failure.

The existing `manifest.source` embed form is retained. An explicit multi-input
configuration can instead select LINK embedding or a real post-link MT action:

```toml
[native.msvc.manifest]
mode = "mt"
inputs = ["app.manifest", "compatibility.manifest"]
generated-file = ".cx/local/app.generated.manifest"
```

`mode="link"` uses `/MANIFESTINPUT` with the appropriate application/DLL resource
ID. `mode="mt"` first writes LINK's generated manifest, then calls the selected
toolchain's `mt.exe` on the image, generated manifest and declared inputs. The
normal action sequence and failure handling apply to both tools. `cx check`
continues to perform syntax actions without invoking a linker or MT.

Runtime copying is explicitly enabled for the chosen application:

```toml
[native.msvc.runtime-stage]
directory = ".cx/local-run"
replace = false
```

The default destination when `directory` is omitted is the executable directory.
After a successful build, `cx run` copies only the DLLs declared by the selected
workspace link closure and installed material records. The selected destination
is prepended to the child runtime path. Different DLL sources with the same
destination name, source/destination aliases, missing files and unrequested
replacement are reported; a failed stage prevents program launch. Without this
table the existing runtime search-path behavior remains in use. Test targets do
not acquire an application staging step.

`cx debug --compiler msvc -p application` now uses the same project build,
arguments, working directory and child environment before starting CXDBG's
owned local child. `--debugger gdb` or `--debugger lldb` selects the explicit
compatibility path. `cx msvc debug --from request.json` uses the same implementation;
`debug-plan` renders those launch inputs without creating a process. PDB paths
are recorded as explicit declarations, not as a claim that symbols have loaded.
Offline `cx debug symbols --program ... --symbols ...` remains the explicit
material reader; no embedded PDB path or remote symbol server is opened.

Compiler dependency files now include the actual per-source module scan in the
build report and supply recorded module/header-unit edges to the existing
dependency tracking. Link/archive reports append parsed library/object diagnostic
context while retaining original text, original diagnostics and exit status.

Normal plans now include `debugArtifacts`, derived from the actual assembled
compile/link actions. Normal build reports mark each reported artifact as
produced, reused or not reported produced. This describes action outputs without
opening PDB files or implying a successful symbol load. `cx msvc pdb-report
--from request-or-plan.json` renders the same declarations without running tools.
`cx msvc library-kind --from explicitly-selected.lib` provides an explicit local
COFF archive classification (import, static, mixed or unknown), retaining malformed
and unknown-member reasons. It does not add automatic archive inspection to builds.
