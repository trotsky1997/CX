# Core binary byte API 18.5 implementation

`support/cx/core/binary.hpp` adds allocation-free borrowed binary cursors in `cx`.
It includes `text.hpp` only outside the module build (`CX_CORE_BUILDING_MODULE`).
The module build therefore needs the declarations from `text.hpp`/Core byte API,
including `Bytes`, `MutableBytes`, `Result`, and `std::byte`, available first.

`BinaryReader(Bytes)` borrows an immutable input span. `BinaryWriter(MutableBytes)`
borrows a writable output span. Both expose `position()` and `remaining()` as
`std::size_t`; `remainder()` and `consumed()` are available on lvalues only and
return borrowed spans. Neither cursor owns bytes or accepts an owning rvalue
shortcut.

The reader methods return `Result<T, BinaryError>`:
`read_u8()`, `read_u16_le()`, `read_u16_be()`, `read_u32_le()`,
`read_u32_be()`, `read_u64_le()`, `read_u64_be()`, and `read_varuint()`.
The writer methods return `Result<void, BinaryError>`:
`write_u8(std::uint8_t)`, `write_u16_le(std::uint16_t)`,
`write_u16_be(std::uint16_t)`, `write_u32_le(std::uint32_t)`,
`write_u32_be(std::uint32_t)`, `write_u64_le(std::uint64_t)`,
`write_u64_be(std::uint64_t)`, and `write_varuint(std::uint64_t)`.

`BinaryError` exposes `kind()`, `code()`, and `byte_offset()`. Kinds are
`insufficient_bytes`, `invalid_varint`, and `overflow`; codes are stable
`cx.core.binary.*` strings. The error stores no input contents. Fixed-width
operations and varint writes check capacity before changing cursor or output.
Varint reads scan up to ten bytes before committing position; they reject
truncation, a continuation bit on byte ten, a tenth payload above one, and
noncanonical encodings with a zero terminal payload.

The header uses only standard C++ byte access and shifts. It introduces no raw
casts, native wrappers, or FFI. Standard-library allocation behavior is not
special here: these cursor operations do not allocate.
