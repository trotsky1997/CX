# S40 G1: exact selected byte-vector equality

CP102 isolated actual selected SDK missing operation, confirmed by
CP101 matching genuine vendor diagnostic raw
/evidence/S40/receipts/native-descriptor-input-correlation-context-cp101.
native_tuple.hpp146:17..19 actual both const std::vector<unsigned char,
std::allocator<unsigned char>> lvalue operands, no object/link/target.
Actual vendor byte_container_with_subtype tuple equality uses constant
binary byte owner, U64 subtype and bool has-subtype. Existing selected
tuple forwards equality to actual elements. No tuple or vendor change.

Add only same exact selected std::vector<unsigned char,allocator<unsigned
char>> equality. Existing complete owner guard remains (explicit same
type supported guard and guarded size/index bodies). Compare actual
length first, then initialized live byte values in index order, false on
first mismatch, true for all equal incl zero length; no use of capacity,
data address equality shortcuts, inactive bytes, allocation/copy, raw
memory transfer or signed interpretation. No generic nonbyte vector,
packed Boolean vector, ordering or spaceship overload, no arbitrary
allocator or ownership/ABI admission. No new header or packaging count.
Existing exact 79 complete callable guard audit unchanged, no old test
replay; this new free selected function explicitly checks the real byte
element guard and invokes existing guarded operations. Native ordinary
owner remains finite, not full standard vector.

Planned actual direct ordinary selected overlay and matching installed
positive later: independently reserved byte owners with different
capacities260/300, all256 initialized byte values, actual same-length
equality and self, empty and unequal length, 512 ordered single-byte
mismatch queries and 512 restored queries, real tuple tie of const byte
vector/U64 subtype/bool with 5 equal/different byte/subtype/presence
cases, stable pointer/capacity/all256 value integrity both owners.
Actual explicit allocation sizes260/300 plus same observed overhead;
require exactly two paired maps/releases and no compare/tuple allocation.
Real dependencies, typed/stats, ELF/readelf/nm/disassembly, internal link
and bounded target42. Compile-only actual nonbyte, packed and byte
ordering refusals plus real Strict fail closed; direct7 actions,
matching installed3 positive only. Stop actual first refusal, no
prior replay, no claim generic vector/Json equality, Strict evidence,
whole descriptor validator or Native self-bootstrap. Existing CP100
fixture only after matching installed proof and separate root grant.
Not executed yet.

## CP102 retained direct positive and missing-only observer

Actual direct positive matching CP102 selected compiler rc0
2.763504051s trace788957B outer2.883s; raw
/evidence/S40/receipts/native-byte-vector-equality-direct.
Complete dependency49 identities/184840B/186 probes, ELF48744B,
accepted typed/diagnostic facts. Observer expected installed tuple
implementation but actual direct overlay uses source-owned
sdk/runtime/include/cx/native_tuple.hpp, installed tuple wrapper.
No link/target/negatives/installed yet. Correct only this expected
physical path by mode, require actual tuple wrapper; explicit
--resume-from revalidates retained actual argv, trace, guard audit,
object/typed/diagnostic/dependencies/stats. Links retained accepted
object (no recompile), missing target, negatives/Strict; installed
positive separately only after actual direct pass. No product change,
prior replay, compiler failure, runtime admission or vendor.

## CP102 actual missing-only direct and fresh installed

Actual retained positive not recompiled; raw
/evidence/S40/receipts/native-byte-vector-equality-resume.
Cumulative direct7/7 PASS; missing-only outer22.367s actual link
3.276066127s/target42 .049857195s, nonbyte5.242879932s/packed
4.194599143s/ordering3.623502500s/Strict3.136732697s all rc1.
Real byte vector/tuple checks passed all256/512 mismatch+512 restored/
5 tuple queries, empty/unequal length/self and actual independent
reserved owner stability; two exact map/release299,339B (total638B,
payload260/300+39 overhead), no comparison/tuple allocation.
Retained complete49 inputs/184840B/186 probes, ELF48744B,
95 functions/1936 LowIR/1697 MIR/9798 code bytes, internal link
10obj1468 reloc36976B image, actual trace4429940B across7 including
original compile. Prior79 guarded callable inventory exact, no old
test replay.

Fresh matching installed3/3 actual PASS, raw
/evidence/S40/receipts/native-byte-vector-equality-installed.
Compile3.888773570s/link3.962631150s/target42 .133163004s,
outer9.376s, actual49 input identities/184840B/398 probes, same
48744B object/95fn/1936 LowIR/1697 MIR/9798 code, link10obj1468reloc
36976B. Same two actual maps/releases638B and fixture checks. No prior
negative replay; trace1429463B. Exact selected tuple and owned vector
headers retained, no extra allocation, no general vector equality,
ordering or Strict admission.

## CP102 sole real prior CP100 correlation fixture

After explicit separate grant, actual CP100 unchanged vendor
correlation fixture now FULL4/4 PASS on matching CP102, raw
/evidence/S40/receipts/native-descriptor-input-correlation-byte-vector-cp102.
Actual compile6.473585579s/link3.095013014s/target42 1.342034038s/
Strict refusal4.576211583s outer21.988s. Explicit ordinary true vendor
path only, typed requested0/all typed work0/no sidecar, no automatic
fallback and prior CP96 budget refusal remains. Actual 2 accepted/20
refused correlations, exact 64-bit role device/inode, count/duplicate/
missing/type/path and seven counted NUL/high bytes/stable owner checks
passed. Actual complete dependency identities111/1377056B/
2905 probes, ELF505168B; 663 functions/14485 LowIR/13570
MIR/92563 code bytes. Internal link17obj5712 relocations/
143760B image. Actual 544 matched maps/releases41949B, no maps
remaining or target file/network/workers. Actual trace2695799B total.
Strict genuine CXN0001 unsupported no object and not executed.
This closes only CP100 actual selected path/identity unit; actual
whole production validator and full typed-report requirement are
unchanged. No original main replay, no whole Native Strict/ABI/lifetime
admission.
