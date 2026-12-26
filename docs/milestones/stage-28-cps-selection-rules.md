# S28 local CPS selection and bounded component graph

This is CPS 0.15 local metadata selection only. It does not assert an
installed archive, header, executable, ABI, module or runtime capability,
and does not fetch, install, invoke, or probe described artifacts. The
actual parser validates the package independently, including recognized
usage field shapes, and an unknown component type is not a selected
component. The resolver takes explicitly supplied eligible candidates
in caller order without changing an already chosen package instance to
satisfy a contradictory later request. Version and required-component
constraints remain checked on every requesting relation.

Portable component coordinates accept the ASCII spelling rules from
CPS: package names allow letters, digits, underscore and hyphen;
component/configuration names also allow colon. The explicit separator
and same-configuration suffix are distinguished; relative coordinates
require actual package identity and double-at requires actual selected
configuration identity. Names are bounded and other characters are
refused by this supported subset. A configuration follows explicit
request, then preference order, then package order, then a sole
available component configuration. Ambiguity or missing explicit
configuration refuses selection; explicitly null override does not fall
back to a base artifact location.

The platform matcher uses real CPS v0.15 field names kernel, isa,
kernel_version, c_runtime_vendor/version and cpp_runtime_vendor/version.
Case-insensitive value matching includes observed ISA aliases
AMD64/x86_64 and arm64/aarch64. Runtime and kernel version minimums use
the existing simple version comparator. An omitted or null package
attribute is agnostic, and an omitted required consumer attribute is
an explicit error. Unsupported nonnull attributes or invalid metadata
are refused, including historical nonstandard runtime/vendor keys.
An ARM descriptor selection is metadata only, not support for running
on that platform. No implicit runtime identity is invented.

Each candidate platform match is checked once during a resolution.
Component/configuration selection is memoized by actual supplied
package identity, component, and explicit configuration (preferences
are fixed within the invocation). Candidate eligibility and graph
visits reuse this actual result; normalized attributes copy only
non-configuration base fields and actual selected overrides. Conditional
usage is evaluated once for each discovered component/configuration
node, rather than repeated visits. Actual resolution counters separately
count componentSelections, componentSelectionReuses, platformChecks,
platformReuses, referenceVisits, and distinct dependencyEdges. Total
selection and reference work and edges are bounded at 65536, as well as
the configured depth/component limits. Graph cycles are rejected with
coordinates; dependency modes propagate compile/link/runtime usage
only where required. Static link order places requesters before
dependencies. Counters are actual invocation work, not artifact proof.

Direct unit tests/cps_s28_selection_unit.cpp checks the distinct
selection/platform/work counters, exact graph role/target/version,
configuration suppression and dependency diagnostics, and actual work
bounds. Existing component coordinate and platform units migrate to the
actual specified names and context. Independent
tests/cps_s28_selection_cli.py exercises an authored explicit candidate
diamond, platform switching and missing/invalid metadata, wrong
runtime constraints, no unrequested dependency discovery, graph cycle,
link-only projection, and restoration; no described files are created
or executed. Test source and documentation precede the single shared
CX build. Actual results follow.

Primary references:
* https://cps-org.github.io/cps/components.html
* https://cps-org.github.io/cps/configurations.html
* https://cps-org.github.io/cps/schema.html
* https://cps-org.github.io/cps/searching.html


## Actual final acceptance

The one shared configured CX build completed 81/81 actions, rc0,
wall 126.748904159 s (actual link 12.705 s, retained PCH). The direct
current selection unit compiled and linked against the same actual
configured production object files/libraries, replacing only main.
Compile/link/run rc0/0/0, respectively 4.636336441 s, 12.863409577 s,
and 9.770851 ms. All 28 checks passed. The actual diamond reported four
component selections and four selection reuses, three platform checks
and four platform reuses, six reference visits and four distinct edges.
The independent local public selection CLI passed all 12 cases (rc0,
wall 0.192709671 s), exercising actual explicit supplied candidate
selection, target and runtime metadata refusal, cycle, link-only
projection and exact restoration. Neither the unit nor the CLI requires
any described artifact to exist or invokes a compiler to consume CPS.
No installed or executable capability is asserted. Actual current
receipts are in the stage-owned receipts/final and receipts/unit.
These are measured observations, not a timing improvement claim.
