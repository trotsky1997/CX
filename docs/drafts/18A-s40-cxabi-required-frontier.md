# S40 — one distinct actual CX ABI required source action

The original selected canonical Linux-x64 dev plan contains 18 packages
and 938 actual source actions, including exactly
`tu/cxabi/src/runtime/cxabi.cpp`. This real required ABI translation unit
is not the main entry or cxrt implementation. It includes the genuine C
ABI header and cxrt result declaration, translating accepted count,
invalid action, callback failure, and exceptions to actual C ABI
status values. It has distinct raw pointer and external callback/runtime
ownership/exception boundaries; no blanket Strict proof is assumed.

`tests/s40_native_cxabi_frontier_cli.py` admits only the exact retained
canonical source inventory and actual published task package manifest,
cross-checks the selected plan's package cpp, sources and common flags
against that manifest for the real dev profile and target. The actual
single probe uses current selected Native Strict C++29 freestanding
SDK, both actual manifest definitions and the three real common warning
flags, preserves actual structured diagnostics/safety/typed receipts,
requires only the real CXC process/no external IP and rejects publication
if the actual compile cannot prove the source. It does not replace any
part of the original required source with a test example, does not
synthesize module graph acceptance or count a link/self-host generation.

Run only once after the matching string_view SDK is installed and
positive gate verified, alongside the distinct original cxrt probe.
Record exact actual frontier and resolve only concrete distinct
prerequisites; no repeated known-blocker runs. S40 G1 only.

## Actual distinct required source probe

After the genuine corrected matching selected string_view install,
the single exact original cxabi source reached Native Strict analysis
rather than the former missing header. Compiler rc1 in
**1.983712000 s**, outer **2.092398709 s**; actual structured
diagnostic complete=true, 64 diagnostics with zero omitted; actual
sourceFunctionsChecked=4, statements=16, expressions=13, type identity
checks=267, lookup identity checks=32, conversion checks=7.
The first three actual sites, all CXN0001, are:

* `src/runtime/cxabi.h:13:1`: type alias outside checked native scalar identity.
* `src/runtime/cxabi.h:14:1`: enumeration outside checked named scoped fixed unsigned-byte declaration.
* `src/runtime/dispatch_error.hpp:7:1`: class declaration outside checked fixed scalar-field object scope.

The actual subsequent selected array/other template policy unknowns
also remain explicit. No accepted typed record/object, link or target,
no host fallback. One exact actual CXC process, 1,161 trace bytes,
selected genuine CPP29 and preserved original package warning flags
and defines, as intended. Original raw
`/evidence/S40/receipts/cxabi-selected-string-view-frontier/` and sibling
`/evidence/S40/cxabi-selected-string-view-frontier.{log,time}`.
Scope is a real distinct required action, blocked, not a self-bootstrap
generation. The first observed source blockers belong to the compiler
proof owner; no repeat or speculative safety relaxation.
