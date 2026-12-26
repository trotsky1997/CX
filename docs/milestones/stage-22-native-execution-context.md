# S22 – Native execution and lock expression context

The actual selected project is independent from the invocation directory.
A compiled run selects one local app, starts in the caller directory by
default, and accepts explicitly supplied `--cwd` relative to that caller.
An absent or non-directory override is rejected before compiling. Other
interpreter-only options remain unavailable to the compiled route. The
process receipt records the actual directory supplied to the process
launcher and the selected project root; it does not claim filesystem
access from Strict scalar user code.

Native tests select an actual local test target and execute in its member
directory unless that target/case authors a workspace-relative directory.
Explicit and implicit project lookup share this rule. The test receipt
records the directory passed to the runner, and a failure replay carries
an absolute manifest path, exact selection, locked/offline context, and
the case ID. A dependency-free workspace may lock more than one local app
or test, while native module and group compilation retain their exact
earlier narrow constraints. No Hosted fallback or unsupported library
runtime is newly admitted.

The lock reader bounds actual JSON bytes (64 MiB), depth (128), key
events (1,048,576), contexts (4096), and selected package records (65536).
Duplicate keys, bad version/shape, nonregular files, invalid selected
package records, and malformed JSON fail before replacing the document.
A required lock must bind the actual request key, ordered root aliases,
and each local root's relative workspace directory. A mismatched binding
is `locked`, malformed expression is `lock`; a missing required
selection is `locked`. Existing actual compiler/config equality still
determines staleness; this is not resolver implementation, digest
verification, or permission to fetch anything.

Authored direct shape cases: `tests/project_lock_context.cpp`.
Actual Native process fixture: `tests/s22_native_execution_context_cli.py`
with genuine local scalar sources, selected test pass/fail replay, and
actual generated lock mutations confined to an owned temporary workspace.
The direct count and process receipts await the single current production
CX build. Reference for project selection semantics:
https://doc.rust-lang.org/cargo/commands/cargo-run.html


### S22 final actual measured receipt

Final actual execution-context rc0 in 1.036993644 s; cli_paths Native compiled test0 actual rc0 in 4.563281548 s after exact kind=test correction. Actual source-only unstripped internal native checks remain; foreign/strip/archive refused. Isolated context unit compile/run0 in 3.965748389 s/2.971106 ms, actual native_link_profile compile/run0 in 4.335883944 s/30.797861 ms. Initial rejection preserved. Two product TUs plus link3/3 actual14.335215482s. No S23 resolver claim.
