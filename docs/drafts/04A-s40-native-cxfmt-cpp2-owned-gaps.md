# S40 G1 Cpp2 original counted owned gap assignments

Actual CP107 same CP101 original Cpp2 source15577 B crossed unary
move and refused rc1 source293:9..11, 3.689250036 s, no viable
assignment operator for the class object, no object. Actual
Layout.gaps is vector<string>; source.substr is string_view.

Use existing actual own_format_bytes at three identical ownership
boundaries of the same owned gap storage: initial source substring
assignment, present optional<string_view> declaration-gap assignment,
and final newline view assignment. Direct private cxfmt_owned_view.hpp
include; counted helper keeps exact NUL/high/empty bytes, no escaped
source view. Preserve actual source extents, conditions, optional
presence, original final-newline predicate, token edits and owner
moves. Distinct owner-to-view read has_newline(out.gaps.back()) stays
unchanged. No broad conversion, SDK or other source change.

Exact source boundary source15577 ->15663 B with three writes and
one helper include only. Original observer verifies actual owned
helper and selected utility dependency. Same CP101 matching retained
core/lexer/cpp-layout/include, one causal original compile only
after grant. No accepted module or helper replay, no Hosted rebuild,
link or target/Strict/whole formatter claim. Measurements pending.

Actual CP108 exact source boundary PASS15577 ->15663 B: exactly three
counted owner writes and direct helper include, other bytes identical;
no compile/link/target from boundary. Raw
/evidence/S40/receipts/cxfmt-cpp2-owned-gaps-source-boundary.
One actual same CP101 original Cpp2 compile crossed initial view
assignment and reached source344:25..29 no member of that name,
rc1 after3.043032239 s, single diagnostic, no object or accepted
typed/dependency facts, no link/target. Raw
/evidence/S40/receipts/cxfmt-cpp2-layout-matching-owned-gaps-cp108.
No claim later assignments reached individually, no module/helper
replay or whole Cpp2/formatter/Strict claim; six matching accepted
objects retained unchanged.
