# S40 G1 Strict next frontier: actual provider layout source and preopt data

The preceding bounded provider-machine checkpoint observed ordinal5;
see [its measured evidence](s40-strict-provider-machine-frontier.md).
The next producer obligation is ordinal6, same-program-layout-elf.
This intermediate checkpoint targets only the genuine source/preopt
part before independent placed ELF identity and relocation validation.
The real authoritative producer is CXC, not a CX name/byte heuristic.

## Planned source/preopt acceptance (not yet measured)

The actual Program serializer adds providerLayoutSource to each
siteObservations unit row. The initial provider's six typed queries,
in source order, are sizeof/alignof of DispatchResult,
std::unexpected<DispatchError>, and DispatchError. Each is bound to
the actual typed source and symbol provenance; the six scalar items
must reconcile with the same Program's sole typed readonly global
definition. The expected actual values are 24,8,16,8,16,8. The 48-byte
array object has storage alignment16, not a substitution for the
queried classes' alignment8. No claim is made from literal name
matching or just a captured source byte pattern.

The planned genuine matching source controls are:
* observe-positive: provider.cpp with the consumer; actual source and
  preopt evidence observed, six queries, six items, 48 bytes,
  alignment16, actual source position and global symbol.
* observe-layout-wrong-order: wrong-layout-order.cpp actually changes
  the first two query operations; the expected producer reason is
  layout-query-order.
* observe-layout-duplicate: duplicate-layout-object.cpp includes
  the provider and adds a second candidate object; expected producer
  reason duplicate-provider-layout-source.

The negative rows should have no claimed symbol, queries, values or
preopt counts. The other consumer unit has no-provider-layout-source;
do not infer its source layout from the provider. These precise
reason strings are the producer contract to validate, not fabricated
emitted diagnostics. Earlier caller/provider-machine proof status is
read from the actual report, not inferred from a layout refusal.

## Presentation and remaining work

Each genuine observe action still uses the authoritative
cx.strict.task.v2 receipt and actual CXC Program. In the bounded
positive and these genuine source-layout controls, ordinal6 remains
pending with registryRevision2 (six active rules, four pending).
The newly added sub-observation explicitly sets placedElfPending true
and finalAdmission false. Source/preopt readonly item reconciliation
does not establish placed section identity, actual ELF byte roundtrip,
relocations, exception/lifetime, general ABI or final Strict admission.
Ordinary task exit3 pending is not a current scoped Strict check.

The read-only presentation observer consumes only the same actual
lane-owned ActionLedger receipts and raw Program files, checking the
actual source unit/order, provider layout fields, negative reasons and
authoritative formalProof equality and display. It supports positive
text and negative JSON without imposing a new compiler, metadata
probe, query, help, link or target action. There is no new historical
view in this gate; do not claim actual compare/rules/inspect output.
The measured actual paths/counts will be appended after the real gate.

## Actual CP123 measured evidence

The retained genuine three observe groups passed in the corrected local
work/cp123-native-cx-strict-provider-layout-source-corrected/receipts.
The initial observer preflight had no product actions; no compiler
result is attributed to that failed observer. The corrected actual
three CLI actions each used one CXC compile and two metadata probes:
3 CLI, 3 compile, 6 discovery, 12 total product execs. Actual results:

| Action | Exit | Elapsed seconds | Source/preopt layout |
| --- | ---: | ---: | --- |
| observe-positive | 3 | 1.269179794 | observed/observed |
| observe-layout-wrong-order | 3 | 1.118615982 | layout-query-order |
| observe-layout-duplicate | 3 | 1.119846559 | duplicate-provider-layout-source |

The actual positive source symbol is 0 at line4 column12 in provider.cpp,
with six typed queries and values [24,8,16,8,16,8]. Actual same Program
preopt evidence has six readonly items48B alignment16. Both genuine
negative provider rows have sourceObserved/preoptObserved false, the
corresponding exact same reason for each layer, null symbol, zero
line/column/query/item/byte/alignment counts and empty values. Each
actual separate consumer row is no-provider-layout-source with the
same absent/zero fields. Every row explicitly retains placedElfPending
true and finalAdmission false.

All three ordinary compiler actions actually exited 0 and each task
exited pending3. Their actual formalProof first six obligations remain
observed, including normalProviderMachine; their last four remain
pending, including ordinal6 same-program-layout-elf. The task's
formalProof is equal to that of its actual Program; graph metadata
is equal across the three actual reports, registryRevision2. No
source-layout refusal is misreported as a final formal or Strict
refusal, and no ordinal6 result is claimed from source/preopt alone.

The exact read-only presentation observer passed exit0 in
0.077420796 seconds (stdout5974B, stderr0), using those same three
real ActionLedger records and their raw Program files only. Local
work/cp123-strict-provider-layout-source-presentation preserves
observer.json, observer.stdout, observer.stderr and
receipts/presentation.json. Fresh compiler/discovery/query actions
are all zero; no help, link, target or historical view was replayed.
Independent placed ELF roundtrip/relocation identity remains pending;
exceptional control/lifetime, general ABI and final Strict admission
remain pending as well.
