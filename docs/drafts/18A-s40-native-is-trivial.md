# S40 G1 CP67: selected true trivial-type predicate

## Actual causal dependency and scope

Actual matching CP66 original main crossed reverse_iterator and
refused at third_party/include/nlohmann/json.hpp:17524:28,
undeclared nested-name-specifier std::is_trivial<CharType>::value
in actual binary writer to_char_type uint8 branch. Size equality
and real trivial-type assertion precede memcpy of an octet. Raw
/evidence/S40/receipts/cx-entry-selected-g1-cp66-reverse,
actual rc1 3.778928039s, one complete diagnostic zero omitted,
no object/link/target. No vendor changes.

Current matching selected type_traits has is_trivially_copyable and
is_trivially_destructible but not is_trivial. Actual compiler
builtin __is_trivial already exists (dev/src/lex/gnu_builtins.cpp908,
dev/src/sema/analyzer_traits.cpp649–651), evaluates real
trivially_copyable(type) && eligible_default_constructors_trivial(type)
and uses existing actual completeness admission for class traits.
The latter check distinguishes trivial default construction from
copyability and is not mere default constructibility or arbitrary
layout. [depr.meta.types](https://eel.is/c++draft/depr.meta.types)
retains this deprecated trait and describes trivial class/type
requirements. Exact selected is_trivial<T> class derives
bool_constant of the actual intrinsic. No variable template,
new header/provider, compiler source/proof changes or broad traits.
Trait truth alone does not prove initialization, arbitrary object
padding, copying, lifetime or runtime Strict safety.

## Planned actual ordinary measurements (not yet run)

Actual type assertions: cv char/signed/unsigned byte and uint8,
int/double/enum/pointer, complete and unknown-bound scalar arrays,
trivial record/union/defaulted constructor/record array; reference,
void, function and nontrivial default constructor or member
initializer/destructor/nondefault constructor negatives. Actual
trivially_copyable vs nontrivial default distinction on three
class types, no live general class instance. Distinct dependent
size/triviality branch over true live one-byte scalar objects:
actual 256 byte patterns each char, signed char, unsigned char
(768 verified round trips via actual selected memcpy, source
two byte transfers per round trip); no class padding projection,
no claim that vendor hypothetical target signedness branch has
actually executed. Actual incomplete class negative must refuse,
and separate Strict bounded raw byte-copy source refusal, no
negative objects/targets. Genuine explicit source overlay direct
ordinary compile/internal link/target42 plus actual dependency/
typed/ELF/machine/relocations/resource trace. Matching installed-only
positive, then sole original entry causal check; no repeated
prior memory-provider gate or full vendor closure claim. No
canonical edits/actual execution until CP66 immutable and
root/lane6 explicit authorization.

### CP67 actual direct ordinary measurement

Actual first complete direct gate 5/5 using final selected CP66
`installed-g1-cp66-unexpected-report-reverse-runtime/bin/cxc`,
explicit actual owned wrapper/runtime include roots. Actual compile
3.500478848s/internal link 2.121549494s/target42 0.048350119s,
incomplete refusal rc1 1.097248436s, Strict refusal rc1
1.213237409s. Sum of five actual action durations 7.980864306s
(not independent outer timing), physical trace bytes 2,586,143.
Raw `/evidence/S40/receipts/native-is-trivial-direct/` preserves
actual actions/process trace, typed/dependency/diagnostic facts,
ELF/nm/machine/relocs and internal link proof.

Actual accepted complete/cacheable dependencies 24,154 input
bytes/19 identities/62 probes. Actual object3,000 bytes/image
8,192 bytes; two linked objects, 13 archive inputs, 29 decoded/
zero selected members, 12 input and 12 retained relocations,
validated image/inputs. Actual seven retained functions,
116 LowIR/100 MIR instructions, 439 code bytes, eight encode
passes/137 visits/ten relaxation checks, 82 specializations,
peak RSS 19,248 KiB. Ordinary actual nm retains weak true/false
integral_constant values; no static-storage absence claim.

Actual target passed 25 direct source static assertions and
the dependent size/triviality assertions instantiated for three
character types. 768 round trips: each of 256 octet patterns
in actual char, signed char and unsigned char, two size-one
source memcpy operations per round trip. Actual disassembly
of three copy_octet and three roundtrip functions contains
direct byte load/store sequences (movzbl/mov byte; signed byte
return extension for char/signed char), actual three inter-helper
copy_octet call relocations. No memcpy symbol relocation or
selected memory archive member, because actual compiler lowers
the bounded size-one transfers inline. No claim of runtime
memcpy archive invocation or arbitrary object representation
coverage; only these real live scalar cases. Actual target
trace278 bytes, zero maps/releases or selected I/O/network/
thread calls.

Actual incomplete class rc1 at selected type_traits:101:53
`a type trait of an incomplete class type`, no object. Actual
Strict rc1 first CXN0001 type_traits:20:1 template declaration
outside native basic concrete function proof, no accepted
physical LowIR/machine/object/ABI. No broad Strict or vendor
binary writer result claim. Matching selected install and
actual original causal main pending separately.

### CP67 matching installed and original causal measurement

Actual matching selected-only positive 3/3 on
`installed-g1-cp67-transfer-is-trivial-runtime`:
compile 2.671761613s, internal link 1.602518760s, target42
0.031734964s. Actual 24,154 input bytes/19 identities/91 probes,
complete/cacheable dependencies; type_traits/core physically
in matching selected freestanding-headers SDK, no source overlay.
Actual object3,000 bytes/image8,192 bytes, two linked objects,
12 input/12 retained relocations, zero archive members selected.
Actual static trait/768 live byte round trips verified, no target
mapping or release, no selected memory member. Physical trace
1,287,667 bytes across three observed actions. Direct negatives
retained, not repeated. Raw
`/evidence/S40/receipts/native-is-trivial-installed/`.

Actual sole original CX entry crossed prior is_trivial and refused
at `third_party/include/nlohmann/json.hpp:19687:17`, undeclared
`std::prev(this->end())` in actual ordered_map::emplace
after successful append. Actual rc1 4.096274096s, one complete
diagnostic/zero omitted, no object/link/target. Raw
`/evidence/S40/receipts/cx-entry-selected-g1-cp67-is-trivial/`.
No broader runtime vendor coverage or Native Strict self-host
claim.
