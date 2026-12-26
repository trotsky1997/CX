# S28 Native CPS metadata model

Current model scope is explicit CPS 0.15 package metadata only, not
installation, compiler invocation, artifact existence/ABI proof or
runtime consumption. Official sources: [CPS schema](https://cps-org.github.io/cps/schema.html),
[component specification](https://cps-org.github.io/cps/components.html),
[configurations](https://cps-org.github.io/cps/configurations.html) and
[searching](https://cps-org.github.io/cps/searching.html).
This is a bounded supported subset, not a claim of all CPS conformance.

The existing Package is the reusable actual model. Admitted schema is
exactly 0.15, portable ASCII names, simple/custom version schema,
explicit absolute prefix or relocatable @prefix@ path, official
platform fields and recognized component kinds. Unknown component types
remain raw but are excluded from selectable components; a default that
refers to one is rejected. Every recognized base and configuration usage
is validated, including unselected components. Typed usage includes
lists/language maps, definitions, distinct dependency roles, metadata paths,
file set and conditional usage shapes. Opaque extension values are not
execution authorizations. Absolute or @prefix@ paths reject unsafe dot
segments; fileset partial paths are relative. Null configuration fields
remain explicit overrides. Required artifact location is metadata only.

Local JSON reads reject nonregular/linked leaf inputs, unexpected extra
bytes, duplicate names and bounds before creating an arbitrarily deep
DOM. Limits: aggregate 16 MiB, 256 descriptor files/packages, 64 nested
containers, 262144 JSON value nodes, 4096 components, 65536 direct directory
entries. Explicit .cps reads only candidate supplements from its
directory; lexical ordering and exact configuration/identity merge refuse
conflicts, without probing declared artifacts. Other explicit JSON is
one document. Normalized validation reports actual model value nodes
(root included, keys not nodes), nesting depth; native-cps-model-v1 work
includes actual raw files, bytes, directory entries, declarations including
ignored types, configuration records and requirements. In-memory parse
has zero physical file/byte counters. Export validates the same model
without inventing an installed descriptor location and retains raw
extensions. No hashes, unrelated scan, materialization or cache.

Planned actual gates: direct model unit and metadata-only CLI with
configuration merge, canonical export/reparse, unknown type exclusion,
duplicate key/depth/identity refusals, restored same exact model.
Shared build and actual receipt to follow.

## Actual S28 observations

The sole shared normal CX increment completed 81/81 actions in 126.748904159 s (link 12.705 s), rc0. The actual direct production-unit compile/link/run all passed, 5.077601777 s / 13.568444538 s / 12.532115 ms; actual configured objects/libraries were linked with the unit main only, not a duplicate product build. The same real final CX passed the 7-case model CLI in 0.172029072 s: merged configuration, canonical export/reparse, exact duplicate/depth/appendix identity refusal, and restored same metadata model. Actual merged and restored observations each read 2 descriptor files/484 bytes/2 directory entries, parsed 29 JSON nodes/depth 7, 2 components/2 configurations/1 ignored component; canonical reparse read 1 descriptor/705 bytes/1 directory entry with the same 29 nodes/depth 7, components/configurations/ignored counts. Metadata-only selection, graph, and platform work counters were zero. No CXC artifact new work or install/consume claim.
