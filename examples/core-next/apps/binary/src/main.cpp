#include <cx/core/binary.hpp>

#include <array>
#include <cstddef>
#include <cstdint>

int main() {
    // A record stores a kind byte, a big-endian identifier, and a LEB128 count.
    std::array<std::byte, 16> storage{};
    cx::BinaryWriter writer(storage);
    if (!writer.write_u8(3)) return 1;
    if (!writer.write_u32_be(0x10203040u)) return 1;
    if (!writer.write_varuint(300)) return 1;

    cx::BinaryReader reader(writer.consumed());
    auto kind = reader.read_u8();
    auto identifier = reader.read_u32_be();
    auto count = reader.read_varuint();
    if (!kind || !identifier || !count) return 1;
    return (*kind == 3 && *identifier == 0x10203040u && *count == 300) ? 0 : 1;
}
