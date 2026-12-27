# S40 G1 actual Markdown live owner comparison (draft)

CP153 actual original Markdown crossed missing unary move declaration,
then source81:13 refused comparing a basic_string lvalue to a
basic_string_view prvalue. Its source already directly includes the
private counted owner/view helper. In the actual fenced-body role,
r.text is live and unmutated during comparison. Borrow its counted
bytes through detail::borrow_format_bytes(r.text) for this single
comparison with the exact existing source.substr range. The conditional
owned edit move is unchanged and happens only after the full-expression
borrow has ended. No retained view, implicit conversion, allocation,
generic comparison or new SDK. Preserve source bounds, empty/NUL/high
bytes, edit ownership, language dispatch and other source bytes.

Exact one-source boundary fixture then one current CP144 original
ordinary Native compile using actual core demand, current selected
sysroot and original inventory. No previous requires/Capnp/core/trio
replay. No link, target, whole formatter or Strict admission claim.
Measurement pending.

## Actual CP154 results

Exact one-source boundary exit0 .133620367s, Markdown5107->5136B,
all other bytes identical. One actual current CP144 ordinary
Native original compile accepted rc0 1.745933238s, ELF108368B,
57 complete dependency inputs and complete zero diagnostics.
Strong GLOBAL FUNC format_markdown7275B at0x270 section179.
Exact project imports apply_edits, position_at and format are
the actual current core definitions; no old SDK object mix or
link. Retain original CP153 requires and CP152 Cap'n Proto positive
objects without replay. Seven genuine current formatter objects
now retained; six of twelve current core named demands lack
matching current providers. No original runtime target/Strict/full
formatter or Native generation claim.

Actual raw work/cp154-cxfmt-markdown-borrow-comparison-current,
16 files2140116B, boundary and original receipts.
