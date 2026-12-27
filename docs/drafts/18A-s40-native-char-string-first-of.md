# S40 G1 CP88: selected owning char first-of overload

CP87 actual matching selected union swap crossed previous genuine vendor
json.hpp21185 to json.hpp15158:33..48 (no viable call, rc1 5.355680408s,
one complete diagnostic, no object/link/target), raw
native-descriptor-text-union-swap-cp87. Actual json_pointer::split uses
const reference_string.find_first_of('/',1), later slash pos and tilde
default/pos at15167/15174/15176. Selected native_char_string.hpp has real
counted set/C-string/owning string find_first_of but no char. Its existing
find(char,position) guards position>=size before pointer arithmetic,
calls actual counted char_traits::find and returns index or npos.
https://eel.is/c++draft/string.find specifies the same counted semantics
for single-char find_first_of. Exact new char-only noexcept overload
delegates to existing genuine find, no changed existing behavior,
allocation or new implicit conversion/view/string variants. No vendor
modification, fake parser or generic SDK expansion.

Planned actual evidence not run: one const counted512B owner with each
of256 bytes twice (including NUL/high), nine actual default/position/
edge/empty queries per byte,2304 independently checked expected
indices/npos. Real slash and tilde loop shape on const path14B owner
(4 slash matches,2 tilde matches), no JSON parser claim; existing
set count/C-string/owning overload candidates one actual each. Stable
data/size/capacity and all526 original bytes, two live nonempty owners
plus empty; physical target 2 exact matched maps/releases, zero search
allocations, no I/O/syscall other than resource allocation and exit.
Actual noexcept/return type assertions. Actual selected dependency and
typed/MIR/ELF/disassembly, internal link/target42, unsupported view
overload negative at real call and current Strict refusal. No prior
unchanged suite replay. Installed positive only after direct passes.
Genuine previously refused vendor fixture only after matching installed
and root grant; no original main unless actually authorized and
genuine prerequisite positive. No complete vendor, JSON parser or
Native Strict self-bootstrap claim.

## CP88 actual direct gate and missing-only continuation

First actual immutable CP87 direct ordinary compile5.152448103s,
internal link1.809606499s, real target42 .036687848s; actual unsupported
view rc1 1.590892632s, outer8.996s. Raw retained
/evidence/S40/receipts/native-char-string-first-of-direct, actual four
actions. Real negative written token is owner at no-view.cpp4:86..90
in exact owner.find_first_of(set), no viable call complete one/0 omitted;
observer initially insisted member token and stopped before Strict.
Negative remains real, no source/API/fixture mutation.
Corrected observer accepts only exact receiver/member token span of actual
call. Missing-only continuation reread retained four actions, object/link
facts, actual physical outputs/target trace and negative; no replay.
Actual sole Strict compilation rc1 5.175846191s unsupported CXN0001,
no object, outer5.317s, raw
/evidence/S40/receipts/native-char-string-first-of-direct-final.
Cumulative 5/5 actual scoped gate PASS; final runner12261B.

Actual target verified256 distinct bytes,2304 default/position/empty/
boundary queries, real slash4/tilde2 matches,3 affected existing set
overloads, live owner identities/capacities and526 counted bytes stable.
Physical 2 successful maps552/56B and exact releases (608B total)
only the two nonempty owners; no search allocation or target external
I/O. No vendor parser proof, matching installed and actual vendor
causal separate after authorization, no original-main replay.
Actual positive 34 input identities90710B/79 path probes, object22824B,
image20592B,7 linked objects/320 validated input relocations.
Actual ordinary telemetry41 functions/1197 LowIR/1033 MIR instructions,
5573 code bytes,191 reported compile relocations. Actual total five
action trace2844155B (retained four + sole new Strict); physical
dependency/typed/ELF/disassembly and link receipts preserved.

## CP88 matching installed + actual vendor frontier

Matching installed positive actual3/3 PASS no source overlay, raw
/evidence/S40/receipts/native-char-string-first-of-installed. Compile
3.023655726s/link1.630631681s/target42 .033959781s. 34 input identities
90710B/214 probes, obj22824/image20592/7 objects320 relocations;
actual all2304 query checks, slash/tilde/affected sets and stable
owners, physical two mapped/released extents608B, trace1402536B.
No negative replay.

Actual separate single CP84 vendor descriptor fixture with matching
SDK, raw /evidence/S40/receipts/native-descriptor-text-char-first-of-cp88.
Semantic rc1 4.806403616s trace766503B, one complete diagnostic zero
omitted, json.hpp21473:56..66 "undeclared name in a nested-name-specifier"
on exact std::add_pointer<ReferenceType>::type in get_ref_impl.
Prior actual single-char search call crossed; new actual missing type
declaration is independent. No object/typed/dependency output, link,
target, Strict or original-main replay. No vendor/validator closure or
full Native Strict self-bootstrap claim.
