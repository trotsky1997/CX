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
embedded NUL/non-UTF8 octets/source mutation. ## Actual final Native acceptance

First full shared artifact gate rc0, genuine wslc strace, pure
observer2/2 (outer0.075863178 s). Independent workflow inner
1.5660331829994902 s, outer1.646062966 s (actual instrumented
workflow, not a comparative benchmark).

Actual direct Strict exact public byte alias: array alias/layout/
lifetime1/1/1, bounds5/read4/write1, physical64, byte physical64/
read4/write1. Functions1/unsafe0/errors0, validatedLowIR true,
CFG nodes162, machine functions1/instructions82, actual ET_REL
2744 B. Actual Native internal link objects2/relocations10,
runtime request1/hits0/built1/EH0/RTTI0, ET_EXEC4096 B/entry4194944;
actual executable exit42. Each same-path restored positive had
the same selected array/byte work and ran42.

Four real source refusals: one-past and negative index at
main.cpp:4:12 CX3001 unsupported false ("constant array index is
outside checked extent"); runtime index at 4:12 CX3003 unsupported
true ("array index lacks a proved constant bound"); out-of-range
byte conversion at 4:16 CXN0001 unsupported true ("native scalar
conversion sequence is not proved safe"). The first three retained
alias/layout/lifetime1/1/1 but bounds/read/write/physical0; the
narrowing rejection retained alias/layout/lifetime1/1/1,
bounds2/read1/write1 and byte read1/write1, both physical counters0.
No new object, no link/target execution, previous product bytes
unchanged for all four; restoring the actual source compiled,
internally linked and ran42 each time.

Ordinary actual ByteBuffer/ByteText checked-Result unit used genuine
Course .obj16008 B, linked ET_EXEC12288 B/entry4198672, objects3/
relocations234, runtime member requests10/hits3/built7/EH2/RTTI1.
Actual exit42 validates executed counters for all256 distinct
octets, all65 logical capacities, 2080 writes/reads each, 65 full
refusals, physical sizes64/72/72 B, transactional self append and
replacement, copied text bytes including NUL/255 after source
mutation/clear, checked cursor/end and retained owned result.
No claim of allocation-free EH, validated UTF-8 for raw ByteText,
or Strict dynamic wrapper proof.

Total actual audited work22 invocations: ten Native compiles
(six accepted, four rejected), six actual Native internal links
and six actual target executions all42. No external compiler/linker
fallback, no stale target. These are observed final runtime and
artifact results, not inferred benchmark speedup.

Reproduce:

    python3 tests/s32_native_byte_text_observe_unit.py
    python3 tests/s32_native_byte_text_cli.py --cxc ACTUAL_INSTALLED_CXC --work ACTUAL_WORK --receipts ACTUAL_RECEIPTS
