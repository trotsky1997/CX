# S40 G1: selected whole-owner counted replacement

CP90 actual previously refused vendor descriptor crosses range move
to json.hpp3109:15..21 no member s.replace(pos,f.size(),t), rc1
5.314294960s, no object/link/target, raw
native-descriptor-text-range-move-cp90. Actual replace_substring template
mutates owning string with const owning replacement, JSON pointer
escape/unescape uses this shape. Selected native_char_string lacks
replace; existing owned_char_storage owns real counted buffer/limit/NUL
and actual allocation provider. No vendor patch or broader overload.
https://eel.is/c++draft/string.replace describes replace behavior; selected
finite profile only this overload: existing contract trap for invalid
position/length, not full standard out_of_range/length_error; actual
allocation failure throws existing real bad_alloc, unchanged owner.
No new stdexcept dependency.

Exact shared try_replace_from whole live owner method:
position/validity, clamped removed count, retained size and checked
limit-minus-retained before addition. Empty no-op; exact whole self
replacement unchanged. In capacity move tail then move replacement
with actual overlap-safe char_traits_core::move. For self, tail
destination starts position+oldsize, at or beyond old payload before
whole source transfer, so no old bytes destroyed early; no unrelated
pointer comparisons. Commit terminator and size. Growth one candidate
allocation, copy prefix/replacement/tail with old owner alive, terminate,
publish/release once; failure preserves data,size,capacity,terminator.
Exact owning char overload delegates actual selected storage; no raw
borrowed or new string_view/C-string overload.

Planned actual gate not run: equal/shrink/insert/no-op/npos/clamp,
whole/self partial in-capacity, clear with empty, embedded NUL/high,
self growth16→32 then distinct growth32→64, source stable; actual
8 escape/unescape shape replacements (independent, not vendor mock),
low-limit storage too-long and invalid-pos refusal unchanged plus
valid self, empty owner growth. Actual 15 owner allocations from
construction/reserve/growth only, exact observed physical capacity+
allocator overhead, no in-capacity replace allocation. Actual
task-local AS limit16MiB (prlimit), one initial8MiB owner with
4MiB+1 counted chars; self append requires 16MiB growth+metadata,
actual ENOMEM and typed bad_alloc, no successful huge map, entire
old payload/ptr/size/cap/terminator checked, subsequent shrink usable;
all actual resources released. Invalid public position empty owner
contained trap SIGILL, no mapping/core file; actual low-limit storage
arithmetic test, no unrealistic public max-size allocation probe.
Unsupported view negative and Strict failclosed. Actual selected
dependency/typed/ELF/MIR/link/target42. Matching installed positive
only after direct pass, no failure replay. Vendor only after matching
and root grant. No full vendor, stdlib, ownership/Strict generation.

## CP92 actual first direct gate

Actual 7/7 PASS immutable CP91 selected runtime, only approved owning
string/storage header changes. Raw
/evidence/S40/receipts/native-char-string-replace-direct.
Outer7.504s, compile2.357390905s/link1.558049544s/target42 .047980366s.
Real equal/shrink/insert/no-op/npos/clamp, in-capacity and growth self
replacement, counted NUL/high,8 escape/unescape replacements,2 low-limit
owner refusals and subsequent usable owner, actual returned reference.
Physical exactly15 construction/reserve/growth allocations at
56,104,56,56,56,72,104,56,56,56,56,56,48,56,56B; total944B and all
944B released, observed constant allocator overhead40B, no in-capacity
replacement allocation. Actual normal owned pointers/capacities and
terminators verified. No target I/O.

Separate actual task-local failure path rc42 .096328022s. Actual
prlimit64(0,RLIMIT_AS,cur=max=16384*1024)=0, one initial successful
8388648B owner mapping, one 96B exception resource, one actual failed
16777256B mmap ENOMEM, no successful >=16MiB mapping. Exact matched
release8388744B. Actual bad_alloc caught; all4194305 original bytes,
size,capacity,pointer,terminator unchanged; subsequent in-capacity
shrink verified usable. No global limit changes or wider stress.
Actual finite invalid-position trap rc-4 SIGILL .093570487s, no
mapping/release, RLIMIT_CORE=0 set task-locally; no core file in
receipt directory (trace signal status includes core dumped).
Actual no-view compile refusal rc1 1.265233670s at exact selected
replace call; actual Strict unsupported CXN0001 rc1 1.686979869s.
No object from either negative.

Actual34 input identities95805B/80 probes, obj39672B/image28784B,
9 linked objects855 validated relocations; actual ordinary telemetry
47 functions/2187 LowIR/2041 MIR instructions12643 code bytes,
507 compiler-reported relocations. Total seven action trace2863113B.
Matching installed positive separate; no vendor causal or main replay,
no full standard exception contract or ownership/Strict generation.

## CP92 matching installed + actual vendor causal frontier

Matching installed positive actual3/3 PASS with no source overlay, raw
/evidence/S40/receipts/native-char-string-replace-installed. Compile
2.206374816s/link1.563375346s/target42 .068706314s. Actual34 input
identities95805B/221 probes, obj39672/image28784,9 objects855 validated
relocations,15 matches maps/releases944B, trace1410841B. Actual normal
functional owner checks; prior failure/trap/negative controls not replayed.

Sole actual previously refused vendor descriptor fixture on matching
SDK, raw /evidence/S40/receipts/native-descriptor-text-replace-cp92.
Actual ordinary semantic rc1 4.506182679s, trace768299B, complete one
diagnostic zero omitted, json.hpp9483:53..64 "no member of that name".
Crossed replace at3109 to actual
ref_stack.back()->m_data.m_value.array->emplace_back(std::move(value))
in SAX DOM callback handle_value; no object/typed/dependency outputs,
link, target, Strict or original-main replay. CP84 descriptor fixture
remains incomplete; no full vendor or Native Strict generation.
