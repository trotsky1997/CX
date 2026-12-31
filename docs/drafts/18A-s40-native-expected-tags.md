# S40 CP46 proposal — actual internal expected constructor tags

**Isolated source/test design; not yet applied or measured.**

Actual CP45 original cxrt first refusal native_expected.hpp:15:1
is the empty value_tag declaration. Repo actual runtime source references
these two internal tags only as the real storage constructor selector
types (default value, provided value, provided error), and the three
matching expected constructor calls. They are not payload fields and do
not own memory. This change uses two distinct fixed unsigned-byte scoped
enum types with separate sole named select enumerators, replaces the three
constructor call selector expressions, and leaves public expected,
storage fields, union alternatives, member initialization/copy and error
payload code unchanged. The internal selector parameter ABI changes
cleanly; no legacy class or alternate path. Do not infer constructor ABI
or assume physical result layout from that source transformation.

Actual affected ordinary fixture uses real storage<U64,DispatchError>
default/value/error, full U64 values and both actual error kinds across
storage/public expected; the same-type storage<unsigned,unsigned> and
public expected<unsigned,unsigned> choose value/error separately.
No inactive member read in the positive, no unrelated copy/void/ownership
retest. Compile-time checks exercise actual distinct enum identity,
fixed U8 underlying type, constexpr named enumerator values, and the
actual no-throw constructor expressions. No assertion of constexpr
union execution. The actual object contains twelve compiler-evaluated
sizeof/alignof values (two tags, two storage specializations, two public
result specializations) recorded from physical ELF data, not a guessed
mixed-union layout. Two distinct source negative controls: untyped
integer selector, error tag with value-only payload. Neither may publish
an object. Actual internal Native link/run42 and trace with no target
allocation/I/O; dependency provenance direct source-owned selected
expected header, then refreshed selected package before one original
causal Strict probe.

Existing named scoped fixed U8 enum declaration proof is genuine but
does not prove these mixed union constructors or their member/return
ABI. Only the actual original causal probe can establish which
declarations were crossed. Mixed active-member/tag lifetime, nested
record field layout and returned aggregate ABI remain distinct pending
requirements. No full self-bootstrap or expected Strict runtime claim.


## Actual CP46 direct ordinary source-owned gate — passed

Raw `/evidence/S40/receipts/native-expected-tags-direct`, actual
retained final CP45 compiler/SDK, source-owned changed expected header,
actual selected wrapper. First five actions: ordinary compile
3.085368221 s, internal link5.463244175 s, target42 0.488628672 s,
integer-tag rc1 3.524730259 s, wrong-tag-payload rc1 2.361237844 s.
Actual trace bytes 2443487. Eleven actual selected
constructor cases and the stated constexpr tag/typed noexcept static
assertions accepted. Actual input closure 22866 bytes/
20 identities/63 probes, object12304 B;
actual internal link2 objects/44 relocations,
image8192 B. Target only execve/exit_group, no output
or allocation.

Physical compiler-initialized 96-byte layout object
cxrt_expected_tag_layout: actual tag size/alignment
1/1 and 1/1;
mixed storage16/8, same storage4/4,
mixed expected24/8, same expected8/4.
These values are extracted from actual ELF section bytes, not
assumed from source. Both invalid constructor controls refused before
negative object publication: integer-tag 4:20 no viable function for the call; wrong-tag-payload 6:20 no viable function for the call.
No new Strict object/lifetime/ABI proof, no repeated old ordinary
expected suite; matching selected refresh and the real original causal
Strict gate are still separate.


## Actual CP46 matching selected installed positive

Raw `/evidence/S40/receipts/native-expected-tags-installed`.
Actual matching installed header/selected wrapper (no source-owned
overlay), compile2.062082534 s, internal link1.602591531 s, target42
0.028117279 s; three actual actions, 1251895 trace bytes.
Physical compiler initialized layout bytes equal the prior source
gate's actual layout: both tags1/1, mixed storage16/8, same storage4/4,
mixed expected24/8, same expected8/4 (size/alignment).
Actual dependencies22866 B/20 identities/
128 probes; object12304 B, internal link2
objects/44 relocations, image8192 B.
Actual target execve/exit_group only, no allocation/output. Prior
two actual direct refusal controls retained, not repeated. The
changed selected package path is now exercised; the original causal
Strict probe is separate and no runtime expected Strict/union/ABI
or full self-bootstrap proof is claimed.
