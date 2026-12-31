# S40 CP33 actual fixed protocol names

Actual src/main.cpp previously constructed the fixed seven-name
std::set solely for membership (serve, mcp, dap, lsp, repl,
debug, protocol). Comptime-first: direct constexpr counted byte
predicate dispatches by exact lengths, compares only matching
fixed candidates, no startup dynamic set or owned temporary.
Actual main passes its existing owned string's data/size,
preserves exact case-sensitive names and embedded-NUL distinction.
No replacement of actual ordered sets elsewhere; Options and
SDK duplicate selection still need genuine set.

Actual selected Native fixture checks all seven static_assert
names, invalid length/case/NUL/null, and fresh runtime argv for
seven positives and seven negatives plus counted NUL/null.
Actual accepted compile/link/target and physical dependency
receipts; unproved dynamic-view Strict remains outside this
ordinary scope. No full prior main/PCH rebuild or broad string
facade. Evidence pending.

Actual first fixed-protocol Native direct PASS, raw
fixed-protocol-native. Compile .277076975 s, 3704 B object,
seven real input identities, actual accepted/completed and
static_assert checks; internal link .288553715 s, three
objects/27 relocations/8192 B image; target42 .006914952 s,
seven exact positive argv and seven negative argv plus
embedded NUL/null checks. Real prior selected SDK, no
provider/PCH/old main fixture repeated. No heap-owned
fixed-name set remains at the actual main dispatch site.
