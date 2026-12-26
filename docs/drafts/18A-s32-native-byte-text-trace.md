# S32 actual bounded Core byte/text/UTF-8/CSV independent acceptance

The public ByteStorage alias is the actual unsigned-char 64-byte representation
used by ByteBuffer and the byte-oriented data family; the Strict fixture uses
two complete explicitly initialized local instances (128 physical bytes).
Every byte is read, replaced by 255 and read again. Require actual
bytePhysicalRegions=128, byteReadChecks=256, byteWriteChecks=128 and inherited
arrayPhysicalRegions=128/arrayBoundsChecks=384. Actual compiler proof,
machine/ELF validation, internal cxclinker and accepted executable 42 are
required. Separate compile-only exact refusals cover constant OOB,
unproved dynamic index, incomplete initialization and local element
reference escape; they must not publish objects or execute rejected products.
The selected proof scope is native-core-byte-array-v1, not a claim that
the arbitrary ordinary algorithms have been proved safe by Strict.

Ordinary Native Course executable independently checks 32 repetitions of
fixed-capacity ByteBuffer: append 32 real octets, self-append to 64,
checked read and cursor each of the 64 actual bytes, fail without cursor
advance, truncate/set and full/capacity/value/invalid-index unchanged.
This checks 1,024 single-byte appends, 1,024 self-append copied bytes,
2,048 checked reads and 2,048 advancing cursor reads, and raw owning
ByteText with embedded NUL and 255 distinct from validated UTF-8.
No heap, C-string sentinel, or borrowed pointer is involved.

Each of 32 ordinary rounds builds 64 UTF-8 bytes in ByteBuffer and
Utf8Text using 25 Unicode scalars of all four widths, including U+10FFFF.
For both representations check actual validation examined=64/scalars=25;
then decode each scalar at the actual byte offset, checking exact scalar,
sequence width, examined byte count and subsequent offset. Across each
representation this means 2,048 byte reads per validation workload and
2,048 byte reads per individual-decode workload; no extrapolated timing
assumption. Exact overlong, surrogate, out-of-range, bad continuation,
truncation and invalid-lead cases preserve no consumed scalar, with actual
examined byte/offset fields and bounded output preservation on insufficient
capacity or invalid scalar. This follows RFC 3629 sections 3–4
(https://www.rfc-editor.org/rfc/rfc3629.html), shortest form, no surrogate
or values above Unicode maximum; it is not grapheme/normalization coverage.

The genuine ScalarCsvRecord bounded logical record implementation receives
a 28-byte RFC 4180-style record carrying five fields: unquoted ASCII,
quoted comma, escaped double quote, embedded CRLF and an opaque four-byte
UTF-8 scalar. Across 64 rounds verify actual decoded field lengths,
quoting flags, all 15 payload bytes, checked invalid field-relative access,
exact source byte/payload/quote/field/terminator work counters and identical
re-encoding. Expected actual per-round decode 28 input byte visits and
15 staged payload writes; encode 15 payload byte visits and 28 staged
output writes; both 8 quote bytes, 3 quoted fields, 1 escaped quote,
1 record terminator. Decode rejects truncated quote, truncated CRLF
and ninth field without altering previous record; encode into 27-byte
capacity rejects a 28-byte record and retains a sentinel prior buffer.
The accepted record is re-encoded exactly after errors. This is a bounded
one-record byte-oriented contract (8 fields, 64 payload bytes), not whole
CSV file streaming or implicit UTF-8 validation. RFC 4180 section 2
(https://www.rfc-editor.org/rfc/rfc4180.html) documents quoting, doubled
quotes, and CRLF. UTF-8 validity is independently verified, not inferred
from CSV acceptance.

The independent executable runner
`tests/cx_s32_native_byte_text_trace_cli.py` uses genuine current installed
CXC, actual public support headers, Strict .o and ordinary Course .obj,
internal link proof and target return42 after all runtime predicates.
Per-PID strace independently records actual native compile/link/target
execs and file/syscall work, including no external compiler/host header
fallback or IP connect. Monotonic observed elapsed and actual producer
counts are retained. No artificial benchmark, host compiler substitution,
generic safety or S33 Regex claim.
