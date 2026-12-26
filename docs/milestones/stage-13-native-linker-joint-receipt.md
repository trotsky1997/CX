# S13 · Native internal linker — joint actual receipt

Actual acceptance 2026-12-26. Both repositories contain actual current implementation, unit and instrumentation tests, documentation and true final local dogfood. Current Linux x86-64 internal ELF linker, not S14 runtime/EH/TLS, S20 generic Strict crossproc, S26 product incrementality or complete platform linker. No GitHub Actions; no external compiler/linker fallback. Standard archive packer explicitly separate from internal linker.

## Source and strict-safe gate

The native linker handles actual selected object/section/symbol/relocation input, typed machine/ABI source proof retained for Strict compile. Real relocation width/range and entry definition, symbol/name/string/record/section bounds and output image/segment protections are checked; unsupported, duplicate and unresolved references fail closed. Actual ELF header/entry range, expected load segment RX/R/RW protections and non-executable stack checked before publication. Native ELF image and link-facts use private staging and controlled rollback of prior valid bytes when failure occurs. No fresh executable or facts published after invalid input, CX caller refuses stale output. Structural link proof does not automatically assert arbitrary cross-TU source safety. Ordinary Native multi-object/archive separately identified; invalid buffers and objects are reader-only or rejection tests, never executed.

CX retains compile native-abi-scope-v1 and requires actual native-link-scope-v1 from --link-facts FILE, genuine CPU/cxclinker producer, required actual counters/validatedInputs/validatedImage, fresh bounded sidecar, physical regular executable size/owner execute bit before accepting. Reports actual link facts keyed by target and real timings; rejects Hosted/old SDK, missing proof and errors rather than running old executable.

## Actual tests

- CXC initial actual46 CXX TU /19.399s, final affected shared42 CXX TU /19.186s. PA25 original **7/7** actual; standalone real transaction/ELF unit and actual link/run42, 4 negative and preserved prior bytes; link JSON unit passed. Historical weak/archive original tests actually passed with correct explicit Native integrated assembler route -x assembler-with-cpp; first old .s invocation selected incorrect parser and failed, preserved in evidence. No external assembler fallback.
- Actual safe input/reloc/image direct reader/model unit **52/52**, unique CLI **7/7**, inherited actual Strict CLI **163/163** rerun on final exact candidate (58 genuine native ELF internal links/executions, 81 Strict rejects, 24 frontend/route rejects). Actual final CLI7 0.064s, inherited3.645s, existing source-built direct unit reused 0.003s. Real direct valid proof 2 objects including runtime,12 input sections/18 symbols/11 checked relocations, applied11, entry4194592 text215/BSS24, 4096-byte ELF. Absent/nontext entry precisely rejected, prior bytes retained, no execution of malformed output.
- Independent final real 12 non-packer invocations,49 actual archive-pack calls, actual small reader controls 2+2+3 pass. 145 real Native objects, 48 standard indexed archives, 144 member decodes/96 selected. Actual image98 objects/197 sections/202 symbols/298 relocations, text4039/data192/BSS216/8381 bytes/entry4198416; valid internal execution42. Three actual order variants (primary, archive main, direct object interleaving) run42; four true wrong-order/missing/duplicate/truncated controls refuse, prior bytes/report or fresh absence enforced. Direct GNU32 archive reader actual two object members/two index entries and three controlled rejects. WSL independent 12+49 first-pass actual audit: actual ar49, CXC8, unit1, target3; no external compiler/linker fallback; primary measured link3.02016ms/runtime0.245795ms on WSL.
- CX consumer independent actual unit exit0; independent fixture final pure **5/5**. Final exact real default run42, accepted link proof two objects,11 relocations,5 output sections,11 symbols,215 text bytes,4096 image bytes,entry4194592. OldSDK/Hosted and actual missing main public CX4010 refused; no stale executable executed. Actual build218406us/TU97612us/link48892us, whole3.422370327s.
- Actual independent two-TU Strict project separately compiled with proven native-abi-scope-v1 and accepted structural native-link-scope-v1 then run42 (four compile/two link/one exec actions); no general cross-TU Strict assertion. Separate explicitly ordinary Native five-object archive fixture: 5 CXC compiles,7 internal links,2 ar packs,4 valid target execs all return42. Three indexed members, actual selected2 including bridge-to-payload relocation, unused unresolved dependency not selected. Actual ET_EXEC x86-64 4115 bytes/entry4194640, two direct cross-TU call relocations; accepted proof objects4/relocs13. Exact unresolved symbol archive_payload from libwitness.a(bridge.o) and duplicate inputs reject, preserve old exact valid image/facts without stale execution; wrong-kind inert input refuses fresh image/facts. Genuine recoveries run42. Actual independent runner1.879439431s; outer1.953352863s. Test-only first-pass assertion errors on public CX4010 wording, target-keyed report shape and precise archive-member provenance corrected to actual results without modifying or rebuilding production; final same artifact three gates real rc0.
- Final independent WSL audit total8.873247651s; no external frontend/linker.

## Measured efficiency and build

Same genuine 48-archive/145-object fixture initially repeatedly scanned prior object/symbol prefix; actual incremental per-link prefix/defined/pending state preserves archive order, weak semantics, unresolved FIFO, actual synthetic main insertion and conflict/relocation checks, with new synthetic suffix moves counted.

| Same actual workload | Initial | Final |
| --- | ---: | ---: |
| Prior object scans | 2304 | 1 |
| Prior symbol visits | 9168 | 3 |
| Selected-member symbol visits | 383 | 383 |
| Actual new synthetic suffix moves | 0 | 95 |
| Inclusive symbol visits plus moves | 9551 | 481 |
| Wanted / index queries / hits | 2447 / 143 / 96 | 2447 / 143 / 96 |
| Actual member decodes / selected | 144 / 96 | 144 / 96 |
| Whole link invocation observed | 13.577475ms | 9.503348ms |
| Internal link phase observed | 0.664402ms | 0.622908ms |

Actual inclusive work reduced **94.96%**, prior object visits2304→1, prior symbol9168→3. Same actual object/section/symbol/relocation/image sizes and execution unchanged. Single observed whole invocation elapsed -30.0%, internal phase -6.25%; no generalized speed claim. Archive-main regression selects97/prior0/synthetic moves96 and run42, direct interleave selects94/prior3/symbol11/moves93 and run42. All four original failure/transaction cases preserved.

Actual production CX regular same-config **3/3** required actions: link.cpp/commands.cpp two true TU5.323/8.703s and final normal link9.004s, configure0.086506143s, total18.006089571s. Same actual139523918-byte PCH reused; normal Ninja dependency explain exactly two changed inputs. Full current actual cache archive302893665 bytes in12.197525248s including real configuration/deps/objects and source. Previous stage workload differs; no unsupported controlled speed comparison.
