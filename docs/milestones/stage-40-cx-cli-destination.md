# S40 CP37: exact borrowed CLI destination role

The real matching CP36 original CX main crossed <deque>, then stopped at
arguments.hpp:6:2 <variant> via main.cpp:9. Actual 3.226648001 s, rc1, no
object/link/target. Raw /evidence/S40/receipts/cx-entry-selected-g1-cp36-stable-append.

The one actual CLI variant use never owns a value: it was monostate for help
or exactly eight concrete borrowed pointers. Only Field construction, Field
type and Field assignment read it; no visit, generic variant value lifetime
or alternative mutation required. Replace this dependency with private
CliDestination: exactly eight typed live-lvalue constructors (bool, string,
vector<string>, int, unsigned int, uint64_t, double, filesystem::path), one
private object pointer and one private tag. Default is none for help. No
arbitrary raw/nullable constructor, union, reinterpret_cast, reference
ownership transfer or allocation. A typed getter tests the exact tag before
the standard T* -> void* -> T* round trip. Path remains distinct from string.
Each binding can be copied as a nonowning role; the original Options referent
must outlive parse. This is ordinary selected Native, not a proof that an
arbitrary erased or dangling pointer is safe under Strict. No generic
std::variant facade, old alias or other variant migration.

The actual Field/Command construction/option/flag/value/type/assign paths
consume this same private role. All numeric parse, validation, error text,
statuses, text/list behavior and Path construction remain as before. Pointer
dereference count is reduced from pointer-to-pointer alternative access to
the exact typed pointer; no performance claim before measurement. On Linux
x64 direct fixture checks the actual 16-byte role, all eight addresses, eight
matched and 64 mismatched getters over none and typed cases, caller referent
updates for all eight, copy/reset. Actual SDK concrete string/vector/path
types, not substitutes. The direct gate checks actual selected dependencies,
physical object/link proof, exact matched owner mapping/release, two rejected
non-role construction attempts and fail-closed Strict scope. A real compiler
conversion refusal is a blocker, not grounds for waiver.

Existing actual hosted tests/cli_destinations.cpp exercises real
Field/Command/parse for all eight types including Path vs text and help,
plus five invalid typed values (104/105), empty list token (105) and prior
bounds/registration/rollback controls. Use only actual fixture, arguments
and path_conversion translation units with configured flags, no PCH,
assertions enabled. No full CX rebuild or Native selfhost claim. After direct
and hosted gates, actual original main once on matching candidate if root
directs. Actual direct and targeted hosted results below; original main result below.

## Actual Native selected role and targeted production parser test

Raw /evidence/S40/receipts/cli-destination-native: all six actual actions reached expected outcomes; genuine CP36
selected SDK, no overlay. Actual compile 1.784408015 s,
55120B object and 56 input identities. Actual internal link 0.273841724 s,
10 objects/1403 relocations/41072B physical ELF image, validated inputs/image,
EH2/RTTI1, selected memory decoded/selected 1/1 and selected cstdlib member 1.
Target42 0.025124110 s, actual 16B binding role, eight exact typed identities,
64 nonmatching getter checks, help none, eight caller updates, copy/reset.
The actual referent operations produced four matched maps/releases, zero
residue. No separate role allocation is claimed from these aggregate calls.
Actual null constructor refusal rc1 0.592378796 s (null.cpp:3:37 no viable function);
unsupported float lvalue rc1 0.585646777 s (unsupported.cpp:3:51 no viable function);
same-source Strict rc1 1.497347934 s (class/template declaration outside
current proof). All three no object; no arbitrary erased pointer proof.

Targeted actual hosted raw /evidence/S40/receipts/cli-destination-maintenance:
- Changed actual fixture: 2.907123413 s, 214856B object, rc0.
- Changed actual arguments: 3.021729687 s, 324408B object, rc0.
- Retained unchanged physical CP36 path_conversion 378688B object: 363 actual dependency paths, 0 newer/missing; no repeated compile.
- Link 1.221196797 s, 339872B image, target0 0.008386623 s.

Configured actual maintenance flags, assertions enabled, no PCH. All real
Field/Command/parse eight types and six invalid controls plus prior bounds,
stable registration and rollback passed. This is a targeted maintenance
product test, not the Native CX executable or a self-bootstrap generation.

## Actual original CX main frontier

One actual canonical original CX main compile on matching selected CXC crossed
the prior variant blocker, then stopped at support/cx/core/bounded.hpp:18:2
<ranges>, through prelude/HTTP problem/API worker/native_api_service to
main.cpp:22. Actual 3.779497979 s, rc1; no object, link or target. Raw
/evidence/S40/receipts/cx-entry-selected-g1-cp37-destination. No Native CX
product or full self-bootstrap generation claim.
