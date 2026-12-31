# S40 G1 current original formatter ASCII roles (draft)

CP146 actual current Markdown, C++29 requires and Cap'n Proto
owners all refused preprocessing cctype while the current same
CP144 core and previous three layout objects were genuinely
accepted. These are the actual 11 existing byte-classification
calls in the three original sources, not a broad locale or SDK API.

The private formatter ASCII header owns six unsigned-byte predicates
and one lowercase fold. Exact ASCII byte ranges, C-locale
whitespace six bytes (HT/LF/VT/FF/CR/space), uppercase/lowercase
A-Z/a-z, decimal digits, composed alpha/alnum. NUL and high bytes
are not classified and are unchanged by lowercase fold.
The formatter's token/fence language classification is explicitly
deterministic ASCII, independent of ambient locale. This preserves
the prior C-locale interpretation, not arbitrary locale behavior
or a public cctype facade. Existing extension classifier and already
accepted cxfmt.cpp remain unchanged.

Exact 3 source includes + 11 calls: Markdown language trim/lower3,
requires whitespace and uppercase macro fallback4, Cap'n Proto
alpha/digit/alnum/space4. Keep all token/fence/owner/guard/macro
control logic, underscores, short circuit, original bytes and other
operations unchanged. No speculative fixes for later diagnostics.

The actual direct fixture uses the same private header and all 256
bytes, exact expected six categories/lowercase and counts; one
Native compile/link/target42 and zero allocation syscalls.
Source boundary replays only these exact changes against preimages.
Then each actual changed current original scope once, same accepted
current CP144 core demand, no replay of previous core/other accepted
providers. The observer source extent/own dependency checks update
only the three affected roles. Preserve actual next diagnostics
or physical exports/imports; no link or target of the originals.
TOML cfloat remains separate pending truthful target float model.
No SDK or full formatter/Strict claim. Measurements pending.

## Actual CP147 direct and causal originals

Exact source boundary passed: Markdown4944->5009B/3 calls,
requires8700->8740B/4, Cap'n Proto8702->8747B/4; all other
source bytes unchanged. Actual direct same-header fixture compile
0.254605576s object4408B with 2 actual accepted complete dependency
inputs, internal link0.823385637s image4096B, actual target42 in
0.005448149s. All 256 byte controls passed (6 spaces, 26 lower,
26 upper, 10 digits, 52 alpha, 62 alnum, 26 folds), zero mmap,
munmap or brk calls. No public locale API or full Strict claim.

The three actual original current CP144 compiles crossed prior
cctype preprocessing, each observer0 preserving the following
new complete single semantic diagnostic, actual CXC rc1:
Markdown5009B 1.196209833s, source14:17..19 no viable function
for call; C++29 requires8740B 1.213535955s at78:13..16 same;
Cap'n Proto8747B 1.747742607s at21:12..14 same. No object/link/
target or accepted typed/dependency facts for those originals.
Their actual first blockers now differ from the header gap.
No repeated ASCII direct or original probe.

Raw local work/cp147-cxfmt-ascii-range-current includes same
direct boundary/typed/physical/link/target and three actual unit
receipts, plus independent range scope. Actual ASCII direct
verified the private helper only; no claim that the three original
formatter providers are accepted. TOML not attempted.
