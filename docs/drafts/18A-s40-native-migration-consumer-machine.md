# S40 G1: actual migration consumer Machine snapshot

CP155 actual current main108715B C++29 Strict selected CP144
compiler1/3.156085754s, complete2/0 omitted: selected
native_optional.hpp39:5..17 static assertion failed and exact
class instantiation note std::optional<cx::Machine>. That
selected optional guard bounds inline storage to64B/alignment16.
Machine has four owning strings; actual Context consumer is sole
optional<Machine> field, sole registry assignment per Debug/Release
iteration, 10 conditions plus one dereference in the CMake evaluator.
No general optional widening. Prior actual cli_manifest crossed.
Raw work/cp155-native-cli-manifest-material-original/receipts.

Pure actual Machine fields move to machine.hpp, same aggregate
and same JSON data method; return type deduced from explicit Json
construction at existing cx.hpp boundary. No alternate JSON
implementation or changed JSON shape, other Machine callers unchanged.
Concrete migration ConsumerMachine owns a Machine plus explicit
presence; set copies each actual field into a local staging owner,
then commits four selected string no-throw swaps, publishes presence
only after all copies. A real allocation exception leaves old snapshot
or absence unchanged. Const selected() gives a view into the live
owner, never the caller's target, actual CMake reader checks null
before dereference. Registry assignment now explicit select, actual
consumer condition sites use selected() without changing ordering,
target selection, host/consumer distinction or diagnostics.

Focused direct fixture uses actual production types not a simulated
migration context. Controls default absent, actual owned snapshot of
all four fields, independent original mutation, independent second
context, reselection, empty engaged distinct from absent, counted NUL
and high bytes. Separate real process-local RLIMIT_AS=16MiB failure
mode: actual source 8MiB capacity and attempted second copy, catch
real bad_alloc before and after engagement, preserve initial absence
or old field content/pointers; trace exactly two ENOMEM large map
requests and all successful map/release pairs. No fake provider or
whole interpreter claim. Actual ordinary compile dependency/typed/
diagnostic + internal link/target42 normal and failure, actual
Strict unsupported refusal. Stop first actual mismatch, no replay.
Original main only after genuine direct pass and separate grant.

## CP156 actual direct result

Actual selected CP144 direct5/5, ordinary compile .975105220s
ELF51696B, typed1003629B accepted,36 inputs86914B/285 probes,
61 functions/2224 LowIR/2005 MIR/15985 code bytes. Internal link
.887930672s image32880B/9 objects1043 relocations. Normal target42
.011337711s all actual owner/absence/reselection/count controls,
20 matched map/release pairs1120B. Separate true task-local
RLIMIT_AS target42 .031866628s, exactly two actual mmap refusals
8388648B ENOMEM before and after presence, independent old
snapshot preserved,16 matched successful map/release pairs8389568B,
no outstanding in either mode. No system limit setting change.
Real Strict unsupported negative1/.678115937s no object.
Raw work/cp156-native-migration-consumer-machine-direct/receipts
35 files3933661B. Bounded actual production snapshot proof only,
not whole CMake interpreter, JSON serialization or general Strict.
Original main separately authorized, no direct fixture replay.

## CP159 actual original current main (unchanged CP144 scope)

After actual CP156 direct5/5, one original current main108715B
with selected CP144 C++29 Strict exact prior CP155 argv except
fresh output indices27/28/32; current migration_ir6504B,
ConsumerMachine886B, Machine262B. Compiler1/3.221155231s
complete1/0 omitted, first actual new main.cpp55:41..43
no viable function for the call. The previous optional<Machine>
frontier crossed and actual diagnostic is now in the main source,
not an included header. Diagnostic924B/stderr114 trace1629B,
one compiler exec/no connect; no object/safety/link/target.
Raw work/cp159-native-migration-consumer-machine-original/receipts.
No repeat of earlier direct controls. Separate later selected
SDK transition is not part of this unchanged CP144 observation.
