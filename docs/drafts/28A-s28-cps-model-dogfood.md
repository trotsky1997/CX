# S28 independent actual local CPS model, selection and export (draft)

Task-owned descriptors are genuine CPS 0.15 JSON documents. They do
not claim that their declared artifacts are installed. Widget 2.3.1
compat 2.0.0 has Debug/Release, selected client interface, engine
archive, link-only archive and unselected interface. Both client
and engine reference Atlas headers, so the true dependency closure
has one shared Atlas component; the link-only archive must not
contribute its private compile headers or definitions. Explicit
local Atlas 1.4.0 x86_64 and 1.5.0 aarch64 variants satisfy the
declared version/component requirement, selected by actual explicit
target metadata rather than host execution or SDK/runtime guesses.
Select Debug exact and Release compatibility, and cross-architecture
ARM model only; all file paths are model metadata. Verify actual
selected component coordinates, dependency roles, configuration
override paths, unique headers, compile definitions and link order.
No fake archive/header is created or opened.

Inspect real authored descriptors, compare preserved raw documents,
prefix reconstruction, exact physical input descriptor bytes,
structural node/depth and component/configuration/requirement work.
A separate Future descriptor includes one unrecognized type, which
must remain opaque in raw input, absent from recognized components
and unselectable. Another independent Leaf descriptor exercises a
symbolic declaration plus a header-only default component, no
artifact location. Actual import projection for Widget:engine at
Release is strictly metadata-only with no material availability.
Explicit named prefix search is local; even an actual matching
descriptor in deliberately set ambient CPS_PATH/CPS_PREFIX_PATH
cannot satisfy an undeclared local input.

Actual canonical cx interop cps export writes an independently
placed descriptor with its real CPS 0.15 content. Reparse it at
the new prefix, then resolve again to ensure identical declaration
semantics and actual relocated paths, without materializing or
consuming artifacts. Verify actual selected model work counters
and physical descriptor inputs, separate from native runtime or
package scheduling. Controlled negatives check missing explicit
dependency, unknown and ignored components, missing configuration,
version outside compatibility, target mismatch, unsupported schema,
invalid unselected usage, unsafe path, malformed required version,
dependency cycle, duplicate JSON key, and retired flat command.
Restore each amended descriptor and actually resolve again, never
overwrite the previous accepted exported document on rejection.
Audit actual CX process and local physical opens, zero external
compiler/link/target/fetch/material opens or artifacts.

Official CPS references (0.15):
- Package Schema, https://cps-org.github.io/cps/schema.html
- Package Configurations, https://cps-org.github.io/cps/configurations.html
- Package Searching / Prefix Determination,
  https://cps-org.github.io/cps/searching.html

The fixture observes the selected model surface and exact supported
contracts; it makes no all-CPS compliance, artifact availability,
installed-package consumption, toolchain execution or S29 claim.
Pure extent/trace guards are inert inputs, not actual result evidence.
Retain per-action monotonic times and actual production fields, not
a fabricated benchmark.

Actual final shared CX run pending.

Reproduce:
    python3 tests/s28_cps_model_unit.py
    python3 tests/s28_cps_model_cli.py --cx ACTUAL_CX --work ACTUAL_WORK --receipts ACTUAL_RECEIPTS
