# S40 G1 Strict: source-lowered SysV hidden result echo

The actual prior [entry ABI evidence](s40-strict-entry-abi-active-init-frontier.md)
had three genuine provider entries with the exclusive hidden result
pointer (8 bytes, object24) in RDI and direct scalar in RSI, but
hiddenResultEchoUnproved=3. Their actual independently decoded
provider ranges were 17/17/13 bytes. The System V AMD64 psABI
[Returning of Values, MEMORY](https://gitlab.com/x86-psABIs/x86-64-ABI/-/raw/master/x86-64-ABI/low-level-sys-info.tex)
requires that the callee return the same hidden destination in RAX.

## Planned actual correction and bounded gate (not measured yet)

The real CXC typed source-lowered semantic Void boundary now selects
the existing original-RDI frame home for this exact exclusive result
role. Save the original RDI in aligned 8-byte private storage at
frame -8 within the real 16-byte frame; restore the same original
address to RAX on each normal exit. This is not the potentially
clobbered current RDI, a wrapper, a different calling convention, or
an unrelated ABI assumption. Source semantic Void parts0/reg255
remains unchanged; physical RAX echo is separate. Required sibling
transfer must refuse unless separately proven, and optional tails
must not replace a return with the physical echo operand.

The independently decoded real fixed frame is expected to show
push/mov/reserve16, original-RDI save, existing scalar payload/tag
stores, same private home RAX reload, leave/ret. The planned three
provider ranges are 29/29/25 bytes (83B), 29 decoded instructions,
eight actual payload stores, three returns and three destination
echoes. The expected entry report shows three hiddenResultEchoObserved,
zero unproved, frame16 on three providers, physical echo rows true
for providers and false for caller/tag. It retains semantic Void and
actual typed parameter/alias/storage facts; MIR and placed/decoded
identity, same-program readonly layout and emitted ELF image must
still reconcile. Counts only come from actual reports.

Two genuine selected ordinary CX observe groups (positive/no-plan)
must be run on the matching candidate. The expected registry revision4
and first eight observed/no-plan eight not-run remain; ordinal8
general-abi and final Strict admission still pending. Ordinary task
exit3 is not final admission. No general ABI, all SysV types, other
platform, exceptional or arbitrary lifetime claim.

## Independent real ABI interoperation

Use the same actually accepted group object and report, not a previous
object from another SDK. The separately owned genuine branch provider
executes a clobbering external callee and two normal exits. Independent
system assembler/linker is explicitly a validation route, not the
Native product linker or a Native generation. Five correctly formed
calls write aligned distinct 24-byte result slots, verify the original
destination address in RAX and actual active logical payload/tag.
Three ordinary providers plus two branch paths. The expected actual
target positive exit42 and safe wrong-contract target exit2 are
distinct: the latter only compares against another address after
valid calls, never an invalid pointer call or inactive-field read.
No broader runtime safety or arbitrary caller proof.

Use only retained lane-owned real observations and raw independent
interop receipts for presentation. No extra CXC, metadata, query,
help, linker, target or diagnostic probe. The actual positive and
negative target receipts, precise physical counts, raw paths and
measurements will be appended after the real gates.

## Actual CP128 measured evidence

The two genuine CX ordinary observations passed on local
work/cp128-native-cx-strict-result-echo/receipts. Actual selected positive
pending3 in 1.118840005s, emitted object4616B; genuine unguarded
not-applicable pending3 in 1.068673543s, object4280B. Both actual
CXC compile exits0. Two CLI, two compile and four discovery actions:
eight actual product execs. No new historical view.

Actual positive physical provider rows independently observed
three echoes, 29 decoded instructions/83B, eight payload stores,
three returns, eleven destructor checks, eight caller relocations,
five definitions. The actual entry report has 5 attempts/definitions,
7 parameters, 9 returns, 8 direct calls, 83 MIR instructions,
5 placed/decoded, hiddenResultEchoObserved3 and Unproved0.
Provider frames16 and observed physical ranges29/29/25B, actual
semantic Void parts0/reg255. The source-lowered result metadata
is unchanged; caller and tag rows explicitly false for hidden echo.
The actual placed and independently decoded readonly layout remains
6 items48B alignment16, one roundtrip, two group checks, five decoded
functions, same emitted ELF4616B, imageReused true. The genuine
unguarded no-plan has no provider machine seal, zero echo and entry
counts, no-entry-abi and no physical layout seal. RegistryRevision4:
the positive first eight observed, no-plan first eight not-run;
both ordinal8 and final admission still pending.

The independent actual interop retained this exact positive group
object. Local work/cp128-strict-result-echo-interop-and-lifetime/receipts/interop
contains the actual group ELF check, one genuine CXC branch compile
(2816B object, exclusive indirect result pointer8/object24), actual
branch ELF and disassembly/relocations including s40_echo_clobber,
one independent host GCC/assembler/linker validation image11784B,
and the two actual target exits. Actual action receipts:

| Action | Actual exit | Elapsed seconds |
| --- | ---: | ---: |
| group-elf | 0 | 0.006079695 |
| branch-compile | 0 | 0.024464897 |
| branch-elf | 0 | 0.005489729 |
| branch-machine | 0 | 0.006028403 |
| independent-link | 0 | 0.022885968 |
| independent-target | 42 | 0.000433277 |
| wrong-contract | 2 | 0.000382538 |

Actual verified five correctly formed calls including both call/clobber
branch exits. The safe wrong-contract comparison exits2; no invalid
call or inactive payload check. Independent host link is validation
only, not a product fallback or Native bootstrap.

The read-only presentation observer actually exited0 in
0.114211852s (stdout11766B/stderr0) on precisely those two actual task
rows plus actual seven independent interop actions. Local
work/cp128-strict-result-echo-presentation preserves observer.json,
observer.stdout, observer.stderr and receipts/presentation.json.
It matched actual physical/MIR/ELF fields, retained group object
path in the actual independent link, typed branch identity,
target42 and wrong-contract2 without any new compiler, discovery,
query, help, linker, target or diagnostics. The measured underlying
echo is scoped only. General ABI and final Strict admission remain
pending; no claim of complete Native generation.
