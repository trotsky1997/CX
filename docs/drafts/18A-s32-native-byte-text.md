# S32 Native bounded byte storage and length-bearing text

The selected native public storage type in
`cx/core/byte_storage.hpp` is the actual 64-octet inline
`cx::ByteStorage`, used by `cx::ByteBuffer` in
`cx/core/byte_buffer.hpp` and by composition by `cx::ByteText` in
`cx/core/byte_text.hpp`. The owning byte buffer has explicit logical
capacity0..64 (default64; select a different capacity only when
empty), size, checked byte range0..255, checked signed index read/set,
and a caller scalar cursor that advances only on success. Reads return
values or copy out a value without escaping a borrow. Bulk append and
replacement preflight their exact source length: failure preserves
size/capacity/contents, self-append copies the old source prefix
exactly once, self-replace valid. Replacement retains destination
capacity. Truncate/clear logically reduce length; no hidden terminator
or heap allocation. Copy/move of the scalar storage owns the contents.

ByteText is encoding-neutral raw length-bearing text bytes, not a
C-string and not validated UTF-8. NUL and all octets remain part of
length. It owns its ByteBuffer, and previously returned scalar values
stay valid after source mutation or clear. Actual UTF-8 validation
and encode/decode are distinct checked operations in this stage;
ByteText's truncation can deliberately split an encoded sequence and
is not Unicode-aware. CSV/record consumers share actual checked
ByteBuffer copy-out and transactional replacement rather than
duplicate representation. No general generic/std-backed or
unbounded Text, arbitrary borrow, future regex or module proof.

WG21 working draft [basic.fundamental](https://eel.is/c++draft/basic.fundamental),
[dcl.array](https://eel.is/c++draft/dcl.array) and
[expr.sub](https://eel.is/c++draft/expr.sub) describe the unsigned
character width/range and array/subscript model. The current target
uses eight-bit bytes; unlike standard basic_string
([basic.string.general](https://eel.is/c++draft/basic.string.general)),
this raw owner promises explicit size but no trailing NUL slot.
[RFC 3629](https://www.rfc-editor.org/rfc/rfc3629.html) defines UTF-8
separately; raw bytes here are not presumed valid Unicode.

Direct Strict consumes the exact public byte alias, full explicit
initialization, selected constant in-range byte loads/stores, and
representable byte promotion to scalar. Out-of-range/negative index,
unknown runtime index and narrowing assignment fail closed under that
proof scope (ordinary unsigned modulo conversion is well-defined;
lack of proof does not make it invalid C++). Ordinary wrappers run
separately with real dynamic checked operations. Actual unit observes
all256 byte values, all65 capacities, executed2080 writes and reads,
65 full refusals, stable out/cursor on reject, transactional bulk and
self operations, physical inline object size and owned length across
embedded NUL/non-UTF8 octets/source mutation. Final shared actual
Native compile/link/run and work measurements pending.

Reproduce:

    python3 tests/s32_native_byte_text_observe_unit.py
    python3 tests/s32_native_byte_text_cli.py --cxc ACTUAL_INSTALLED_CXC --work ACTUAL_WORK --receipts ACTUAL_RECEIPTS
