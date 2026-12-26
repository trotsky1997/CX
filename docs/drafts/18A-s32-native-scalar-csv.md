# S32 Native bounded pure byte CSV record

The current public concrete CSV API is cx::ScalarCsvRecord in
support/cx/core/scalar_csv.hpp. It consumes the actual bounded ByteBuffer
by const reference and owns a separate ByteStorage with at most 64 bytes
of decoded payload and eight actual field descriptors. The descriptors
identify logical field order, decoded length and original quoted form;
field_info and try_byte perform checked accesses and leave caller outputs
unchanged on refusal. No pointer, view, allocator, filesystem, regex or
hosted standard library is exposed. This is pure single-record decoding
and encoding, not a stream, file parser, CSV formula evaluator, schema
inference, JSON or high-level table engine.

The state machine follows the relevant [RFC 4180 section 2
grammar](https://www.rfc-editor.org/rfc/rfc4180.html#section-2): commas
outside double quotes, literal commas and CR/LF inside double quotes,
escaped double quote pairs, and an optional final CRLF. Bare LF outside
quotes, quote in unquoted field, non-delimiter after closing quote,
invalid CRLF, extra record and truncated quote/CRLF fail precisely.
An empty input is one empty field and a trailing delimiter introduces
an empty final field (the grammar allows empty non-escaped fields).
The input accepts printable ASCII plus opaque non-ASCII byte payload;
NUL, DEL and other controls fail, except CR/LF within quotes. This
extends the ASCII TEXTDATA profile for an explicitly byte-oriented
encoding without asserting UTF-8 correctness; the separate UTF-8
validator owns that contract.

The decoder reads each actual input byte once into one staged owned
record and appends decoded payload at most once per consumed byte.
The first refusal reports the exact zero-based input byte position
(or input size for a truncated-end error); none of the staged record
becomes visible before complete acceptance. The encoder visits each
accepted decoded field byte once, retains the actual original quoted
form, doubles embedded quote bytes and optionally emits CRLF. It
stages bytes within the actual destination logical capacity and
publishes with ByteBuffer::try_replace only after complete success.
On failure its offset is the would-be output byte position and
the previous destination remains unchanged. Its empty default
(record not yet decoded) is refused rather than misrepresented as a
valid field.

ScalarCsvWork records actual bytes consumed, staged bytes produced,
completed fields, observed/written quote bytes, opened quoted fields,
completed escaped pairs, completed record terminators and exact
error_offset (-1 on success), reset on every call. These are explicit
algorithmic work counters, not physical syscall or machine instruction
estimates. Actual valid input, quoting boundaries, malformed and
capacity failures, roundtrip bytes and failed-output retention are
checked by the independent program against the public API.

The complex runtime record decoder/encoder runs under explicit ordinary
Native with no implicit safety downgrade. The real current Strict
byte-array scope is directly tested by a user-level bounded byte
storage witness with actual constant-index reads/writes and actual
out-of-range/unknown-index rejection; it is not a full runtime CSV
Strict proof. Actual CXC driver and internal linker, dependency and
physical safety facts and process traces establish current acceptance.
Measured timings and counters follow the real execution only.

