# S32 - Bounded UTF-8 byte/text processing

## Production contract and sources

The new public cx/core/bounded_utf8.hpp consumes the actual ByteBuffer
from this stage through its checked scalar copy-out read. It does not
add a second raw byte representation, allocate or expose unchecked
pointers. decode_utf8 takes an unsigned byte offset and returns the
Unicode scalar, consumed width, actual examined byte count, error
category and offset. A decode error consumes no scalar or sequence
width. The offset is the first offending byte, first missing byte
for truncation, or the invalid requested offset. Success reports the
next offset. An offset at the end is truncated for single decode;
an empty whole sequence is valid.

The algorithm checks RFC 3629 shortest-form one-through-four-octet
ranges and Unicode scalar boundaries. Invalid lead, invalid continuation,
truncated sequence, overlong sequence, surrogate code point and values
above U+10FFFF are distinct categories. A first offending byte is never
revisited; validation traverses only complete prior scalars and
the offending prefix. Its examined count is incremented after each
successful ByteBuffer read, including the offending byte, not on a
failed missing read. Embedded NUL is a real scalar; noncharacters are
permitted Unicode scalar values rather than silently rejected.
No replacement-character or normalization policy is inferred.

append_utf8_scalar first checks the scalar range and capacity; only
complete shortest-form bytes are appended, with an explicit logical
rollback on an unexpected checked-append failure. Utf8Text owns
the same ByteBuffer and permits only valid scalar appends or validated
whole-sequence append/replace. A too-large or malformed input leaves
the old text and capacity unchanged. No external mutable byte borrow.
Byte offsets are not scalar positions; a continuation byte is not a
valid decode start. Whole-sequence import does one validation pass
and the necessary separate copy into owned storage.

Primary references: [RFC 3629 sections 3-4](https://www.rfc-editor.org/rfc/rfc3629.html)
and [Unicode 17.0 Core Specification 3.9 and Table 3-7](https://unicode.org/versions/Unicode17.0.0/core-spec/chapter-3/).
The public ByteBuffer direct fixed-byte-array Strict proof is separate.
This dynamic indexed, ordinary Native byte/text algorithm is not
claimed as a full Strict proof, and no Hosted fallback or standard
library dependency is used. No grapheme, normalization, transcoding,
stream, regex or future text stage feature is added here.

## Test evidence

The actual ordinary Native Course object fixture must internally link
with validated input/image and return 42 only if ten boundary scalars
produce 26 exact bytes, decoding reads the expected widths and exact
maximum wire bytes, all ten malformed cases produce the appropriate
error offsets and examined counts, invalid scalars and insufficient
capacity preserve output, and validated text append/replace rejects
malformed data without changing prior text. It also checks a valid
prefix followed by truncation and an invalid requested offset.

A separate host reference unit exercises all 256 single-byte lead
values (128 valid ASCII, 128 rejected or truncated), exact ten boundary
scalar wire encodings and validated text/capacity transactions. This is
not Native evidence. Measured actual first-candidate ordinary Native CLI passed 3/3 in
0.123447129 s. Actual compile 16.806029 ms, internal link 5.304633 ms,
and final executable return 42 in 0.821110 ms. Internal link accepted
and validated two objects, 126 relocations, an 8192-byte executable
image, one runtime member request and one built member, no EH member.
The executable's success requires ten boundary scalars / 26 bytes,
the exact maximum-scalar wire bytes and per-scalar read widths, all
ten malformed categories/cases with exact consumed/examined offsets,
transactional encode and text append/replace refusal, and the valid
prefix with exact first-missing truncation offset. This is genuine
ordinary Native execution, not a general Strict UTF8 proof.

Separate normal host reference unit compile 0.244772781 s, run
6.87806 ms, exit zero: actual 256 one-byte leads examined, 128 valid
ASCII leads, 128 rejected or truncated leads and 10 explicit boundary
scalars / 26 exact encoded bytes. This is not Native evidence.
Actual process observations and linker receipt are retained separately
in the stage UTF8 evidence directory. No rerun or extra compiler build.
