# S40 G1 CP76: actual CPS operation counted lvalue borrow

CP75 actual sole original main crossed vendor conditional move
traits and refused CX-owned cps_model_cli.hpp11:9..27,
no viable cps_model_operation(operation), actual4.170067998s,
one complete/zero omitted, no object/link/target. Actual
Options::cps_operation declared as string (std::string) in
src/cx.hpp109. Original cps_model_operation takes string_view
while finite selected owned string has no implicit borrowed
view conversion. Three other actual owned-lvalue callsites:
cps_command.cpp434/707 and main.cpp1549. Literal classifier
test continues unchanged.

No implicit SDK owning→view conversion or temporary lifetime
hazard. Existing borrow_format_bytes is deliberately formatter
private; no general reusable helper found. Move exact existing
classifier bytes to src/cps_model_operation.hpp (still same
namespace/signature/six accepted values), with explicit counted
CPS-only borrow helper from a live const string& owner; mutable
lvalue binds const&, both rvalue overloads deleted. Synchronous
call sites all immediately pass the counted borrow into exact
classifier, no owner mutation/escape or temporary. Explicit
string and string_view dependencies, no vendor/include closure
rewrite, new SDK/header count/provider or implicit conversion.
No behavior change to validation, routing or CPS operations.
General lifetime/Strict proof is not claimed.

Planned (not yet run) actual selected ordinary narrow fixture:
uses exact production classifier/borrow header; single reserved
owner reused for four rounds of six accepted real spellings and
eight negatives including empty, install, wrong case, prefix/
suffix, whitespace, embedded NUL and high byte. Actual 56 cases,
24 accepted/32 rejected, 408 counted byte identity checks,
both direct view and nested synchronous calls; initial empty
borrow also verified and original literal calls. Pointer/extent
identity and stable reserved storage checked each case, view
destroyed before next owner mutation. Physical exactly one
owner reserve mmap and one matched release, no allocation for
borrowing/classifying (same owner within capacity). Actual
compile/link/target42 with selected physical headers, typed
and ELF/machine/dependency/trace retained. Actual rvalue/const
xvalue deleted controls and Strict runtime owner/view refusal,
no negative object. No full CPS/main/runtime Strict proof.
Sole original main after actual scope pass, no old SDK gate replay.

## CP76 measured actual same installed SDK and causal original

Matching immutable CP75 selected compiler/runtime, no SDK
source overlay; only actual CX src include. Raw
/evidence/S40/receipts/native-cps-operation-borrow-direct,
actual first PASS6/6 outer bash time11.501s. Compile3.465476745s,
internal link1.928937661s, target42 .040621748s. Actual
35 dependency identities89054B/264 probes, object23960B,
42 functions/1284 LowIR/1105 MIR/5668 code bytes/194 object
relocs, internal link6obj226reloc/image16384B. Actual target
verified 56 counted cases, 24 accepted/32 rejected, 408 byte
identities and all owner/view pointer/size checks, original
literal calls and initial empty; one actual owner reserve
mmap72B, one exact matched munmap72B, no extra allocation
through synchronous classifier/borrow; trace3283200B. Temporary
rc1 1.347874178s use of a deleted function at3:43; const xvalue
rc1 1.631585233s use of a deleted function at3:78. Actual
Strict runtime owner/view case rc1 2.235034688s CXN0001
unsupported, no negative objects.

Sole actual original CX entry with unchanged CP75 selected SDK,
raw /evidence/S40/receipts/cx-entry-selected-g1-cp76-cps-borrow,
actual rc1 4.223987096s, outer4.383s, one actual Native compile,
no link, no object, no target. Prior cps_model_operation live
owner call crossed; next actual cps_model_cli.hpp47:22..32
"no member of that name", one complete semantic diagnostic/
zero omitted. No original acceptance, no implicit SDK conversion,
no generalized lifetime/Strict or full Native self-host claim.
