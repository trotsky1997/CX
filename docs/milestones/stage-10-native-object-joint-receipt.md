# S10 · Native classes and object model — joint actual receipt

Actual acceptance 2026-12-26. Both repositories contain current implementation, unit and instrumentation test source, documentation, and actual successful Native local dogfood evidence. No GitHub Actions or external frontend fallback. Only S10, not new S11 emitter, S12 ABI, S20 generic interprocedural ownership, S26 product incrementality or S40 complete selfhost.

## Native class semantics and strict boundaries

- CXCfronted uses actual ClassEntity and DataMember identity, canonical typed member order and real layout offsets/widths, plus Var/Function to actual physical LowIR SlotId identity. Real `Addr`, typed inbounds `Index`, `Load` and `Store` are mapped to nonoverlapping physical scalar field regions. Actual definite-initialization treats each region separately, including partitioning beyond 64 slots. Exact address type, bounds, use and width remain checked; actual typed IF_TYPED=64 is accepted rather than wrongly treated as an escape, other unproved flags/uses fail closed.
- Supported Strict scope is stack-owned trivial fixed scalar-field objects: aggregate full/partial/default initialization where actual field CFG proves read, direct member reads/writes, distinct object identity, and repeated fresh initialization where provable. Uninitialized field access is precisely rejected; a local member reference escape reports CX2004. Unknown constructor/destructor, nontrivial copy, slicing, dynamic virtual call, union/bitfield, unproved borrow/alias, repeated uninitialized lifetime and unsupported physical uses are explicitly refused in Strict. No claimed general dynamic object or complete ownership proof.
- Ordinary Native separate genuine class semantics: construction, reverse destruction, member behavior, inheritance/copy/slicing/virtual dispatch actual execution through existing Native compiler/internal linker with RTTI/EH disabled in that executable; typed LowIR containing real RTTI dependencies, 2 vtables and 186 instructions emitted, validated and re-read exactly in a separate test. Do not confuse typed RTTI declaration proof with complete runtime RTTI ABI or ordinary Native with Strict acceptance.
- CX uses only the actual `native-object-scope-v1` producer evidence: object layout/lifetime/member/call and physical region/read/write counts, consistent typed and physical evidence, actual validated LowIR, CFG schedule and exact source/runtime/initialization coverage. Scalar TUs may correctly have zero object counts; stale S09, Hosted, invalid or unsafe evidence fail closed.

## Actual gates

- Original PA11–13/PA20–23 scoped courses **21/21**. Direct typed units **143/143**, real Native CLI **150/150** (55 actual valid ELF internal link/run, 75 Strict controlled rejects, 20 frontend rejects); two direct projection units passed. Final direct 5.566s / CLI 3.448s. Initial shared build 166.199931s; final actual necessary two CXX TU increment **5.802509s** corrected exact typed flag false refusal and measured layout hotspot.
- Genuine two-owner Strict fixture: layout1/lifetime2/member6, physical regions4/read4/write6, CFG46 nodes/45 edges/60 visits/15 rounds; partial field2/1/1, const int/bool2/2/2, fresh loop2/1/2. Init negatives source 5:12 (box.tag and box.value), local member escape 4:12 CX2004. Newly accepted aggregate first-byte actually runs7; unsupported overlapping union remains negative.
- Independent actual object instrumentation **12/12**. 512 same-type no_unique_address instances maintain distinct offsets and same exact mixed-type/alignment holes; actual excessive class size and ambiguous base rejected. 70-field actual Strict positive: physical regions70, two partitions, one read/three writes, validated real body. Negative one read/two writes at field-uninit.cpp:77:10 `a.f69` CXN1003, no usable object. Unknown polymorphic Strict CXN0001 at 1:1.
- CX unique consumer targeted independent unit exit0; independent fixture pure tests **40/40**. Actual shared default native-object scope built and ran42; scalar object metrics all zero, CFG schedule30/9, validatedLowIR=true, no unsafe errors; old S09/Hosted and unknown external call 4:12 correctly refused. Real default action timing build190710us/unit85978us/link37978us.
- Actual joint two-TU independent object mutation witness linked internally and executed42 (not incidental constant return). Each TU layout1/lifetime2/member11/objectCall0; physical regions4/read9/write6; CFG81 nodes/80 edges/work95/edge94/round15/schedule367/174/blocks25/instructions80; validatedLowIR=true. Four exact same-source negatives: uninitialized first.tag 6:12 CXN1003, escape5:12 CX2004, copy5:5 CXN0001, ctor2:1 CXN0001. No usable object/sidecar/link/stale executable and each restored42. Actual20 compile/6 link/5 app, elapsed4.509099538s.
- Final real exec audit **12/12** passed. 512 same-type model layout requests2583/builds4/conflicts525 (final WSL physical hash probes2129), 70 actual field regions/positive and exact negative, generated Native run42 and actual validated LowIR roundtrip.

## Measured efficiency and resource boundary

Same exact 512 same-type empty no_unique_address placements, 2583 layout requests / 2581 hits / 4 builds, exact offsets and holes. The actual repeated candidate conflicts were measured prior to fixing the hotspot. Scope: only directly contiguous equivalent placement sequences reuse the already-proven conflicting prefix; different type, data start/alignment/stride changes invalidate this reuse. Actual candidate/probe work is charged, not hidden.

| Real initial vs final | Initial | Final |
| --- | ---: | ---: |
| Layout conflict candidates | 131,852 | 525 |
| Hash probes observed | 170,369 | 2,064 |
| Actual charged layout work | 0 | 525 |
| Analysis elapsed (same test) | 9.00796ms | 6.4723ms |
| Total observed elapsed | 32.471722ms | 31.801192ms |

Candidate work reduction **99.6018%**; observed hash probe reduction 98.7885%, probe totals depend on real hash behavior (another final WSL run counted 2129); single-run analysis time reduced 28.15% and whole elapsed 2.06%, no generalized speed claim. The alternating placement stress reached **1,048,576** actual charged operations and attempted 1,048,577, precise 1054:20 reject without publishing artifact. Resource check retained; no unrelated baseline.

Production CX actual normal isolated incremental build from preserved same-config authentic S09 cache: configuration0.032126167s, no work; **7/7** needed actions (6 TU + one normal link), compile to25.027s, link11.725s, actual total36.849586596s. Real139523918-byte unchanged PCH and other dependencies reused through normal Ninja graph. Complete new real configuration/objects/PCH/source/tool archive persisted 302730958 bytes, gzip-1 actual14.740288753s. Not comparable to old S09 full recovery elapsed as controlled benchmark. No fake count, no manual dependency bypass or link-input staging.

All four gates passed for the scoped current stage. No general claim of fully safe C++ classes, runtime RTTI or complete ABI; later stages supply those contracts.
