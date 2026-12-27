# S40 G1 CP71: selected true scalar type predicate

## Actual causal dependency

Matching CP70 original main crossed decay and refused at
third_party/include/nlohmann/json.hpp:23749:23, undeclared
nested-name-specifier std::is_scalar<ScalarType>::value in real
comparison friend template enable_if. Actual raw
/evidence/S40/receipts/cx-entry-selected-g1-cp70-decay,
rc1 4.069926042s, complete1/0 omitted, no object/link/target.
The corresponding real comparison templates23758–23903 use same
predicate; vendor's alternate three-way comparison source
23646/23679/23704/23725 uses requires std::is_scalar_v<ScalarType>.
That alternate vendor branch is not claimed actually executed.

Selected <type_traits> lacks both genuine demanded spellings.
Real compiler __is_scalar exists in dev/src/lex/gnu_builtins.cpp906,
analyzer_traits.cpp949 calls IsScalar(bare), actual
dev/src/sema/conversions.cpp336 implements arithmetic, enumeration,
pointer, member pointer and nullptr type by semantic identity.
[meta.unary.comp](https://eel.is/c++draft/meta.unary.comp)
specifies scalar type category. Exact selected class is_scalar<T>
derives bool_constant of actual intrinsic, inline constexpr
is_scalar_v<T> forwards real class member. No new provider/header/
compiler source/proof/other traits or vendor edit. Scalar identity
is not implicit convertibility, valid comparison body, pointer/
member-pointer ABI, ownership or lifetime admission.

## Planned actual direct ordinary measurements (not yet run)

Actual 28 type assertions arithmetic incl cv/char/long double,
scoped/unscoped enum, raw/function pointer, member-object and
member-function pointer (type only), nullptr, cv class negatives,
references/arrays/functions/qualified function/class/incomplete/
union/void negatives. Real separate friend comparison template
with actual class-form enable_if (integer/bool/enum selected body),
real _v requires function selecting tested scalar integer/enum/
pointer/nullptr cases; no runtime member-pointer test or broad
vendor comparison. Negative non-scalar SFINAE friend call and
non-scalar requires call must refuse, contradictory scalar reference
static assertion must refuse, separate real Strict raw-pointer
boundary refusal; no objects/targets for negatives. Genuine
ordinary Native direct actual compile/internal link/target42,
typed/dependency/ELF/machine/relocation/resource trace, matching
installed-only positive then original entry causal probe separately.
No generic class/ownership/ABI/Strict proof or full self-bootstrap
claim. No canonical edit/CPU before CP70 immutable and explicit
root/lane6 grant.

### CP71 actual direct ordinary measurement

Actual first complete direct gate7/7 on final selected CP70
`installed-g1-cp70-selected-object-abi-decay-runtime/bin/cxc`,
explicit owned wrapper/runtime overlay. Actual compile
1.412985116s/internal link1.488395580s/target42 0.031696965s,
no-scalar SFINAE rc1 1.047998273s, requires rc1 0.950144425s,
identity rc1 1.048480404s, Strict rc1 1.720098305s.
Sum of seven actual action durations7.699799068s (not independent
outer timing), physical trace3,851,536 bytes. Raw
`/evidence/S40/receipts/native-is-scalar-direct/` preserves
actual argv/process traces, typed/dependency/diagnostics,
ELF/nm/machine/relocs and internal link proof.

Actual complete/cacheable dependencies15,420 input bytes/
14 identities/42 probes; object3,448 bytes/image8,192 bytes,
two linked objects, 13 archive inputs, 29 decoded/zero selected
members, 16 input/16 retained relocations, validated inputs/image.
Actual nine retained functions, 102 LowIR/108 MIR instructions,
376 encoded bytes, ten encode passes/172 visits, 15 relaxation
checks, 104 specializations, 14 class layout requests/13 hits,
peak RSS19,456 KiB. Actual ordinary nm four comparison friend
specializations (int,bool,PlainEnum,Code), four requires query
specializations (int,Code,int*,nullptr) and main. Weak ordinary
true/false integral_constant values remain; no no-storage claim.

Actual all28 direct type identities and actual scalar friend
comparisons and requires calls passed. Member-object/member-
function pointer remains type-only witness, no runtime ABI
test. Actual target verifies int/enum/pointer/nullptr constrained
call and original scalar unchanged, zero map/release, selected
I/O/network/thread activity absent; trace274 bytes.
Actual non-scalar friend comparison rc1
no-scalar-sfinae.cpp:4:19 invalid operands to a comparison;
actual requires query rc1 no-scalar-requires.cpp:4:19
no viable function for the call; actual contradictory reference
scalar assertion rc1 identity.cpp:3:1 static assertion failed.
No negative object. Actual Strict rc1 first CXN0001 selected
type_traits:20:1 template declaration outside native basic
concrete function proof, no accepted physical LowIR/machine/
object/ABI. No whole vendor, general category-to-runtime
ownership or Native Strict self-host claim. Matching selected
positive and original causal entry pending separately.

### CP71 matching installed and original causal measurement

Actual matching selected-only positive 3/3 on
`installed-g1-cp71-is-scalar-return-ordinary-runtime`: compile
2.022005226s/internal link1.885767091s/target42 0.039137367s.
Actual 15,420 input bytes/14 identities/85 probes, complete/
cacheable dependencies; wrapper/core physically in matching
selected freestanding-headers, no source overlay. Actual
object3,448/image8,192 bytes, two linked objects, 16 input/
16 retained relocations, zero archive members selected.
Actual28 static identities and scalar SFINAE/requires runtime
checks passed, zero target maps/releases. Actual trace1,293,934
bytes across three observed actions. Direct negatives retained,
not repeated. Raw `/evidence/S40/receipts/native-is-scalar-installed/`.

Actual sole original CX entry advanced beyond is_scalar and
refused in the selected SDK
`freestanding-vector/include/cx/native_vector.hpp:24:5`,
size of an incomplete class, actual `alignof(T)` within eager
selected element eligibility predicate. Actual rc1
3.984037898s, one complete semantic diagnostic/zero omitted,
no object/link/target. Raw
`/evidence/S40/receipts/cx-entry-selected-g1-cp71-is-scalar/`.
The receipt names no concrete template argument; exact original
incomplete instantiation must be established separately.
No weakening of selected vector safety or full Native Strict
self-host admission.
