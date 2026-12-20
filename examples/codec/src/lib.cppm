module;
#include <cstddef>
#include <cstdint>
#include <span>
export module aurora.codec;

export namespace aurora {
/// Convert unassociated BGRA pixels into RGBA without changing hidden colors.
std::size_t decode(std::span<const std::uint8_t> input, std::span<std::uint8_t> output) {
    if (input.size() % 4 != 0 || input.size() > output.size()) return output.size() + 1;
    for (std::size_t i = 0; i < input.size(); i += 4) {
        output[i] = input[i + 2];
        output[i + 1] = input[i + 1];
        output[i + 2] = input[i];
        output[i + 3] = input[i + 3];
    }
    return input.size();
}
} // namespace aurora
