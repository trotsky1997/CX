#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <array>
#include <cstring>
import aurora.image;

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    if (size < 8)
        return 0;
    std::array<std::uint8_t, 8> v{};
    std::memcpy(v.data(), data, v.size());
    const auto p = aurora::Pixel{v[0], v[1], v[2], v[3]};
    const auto q = aurora::Pixel{v[4], v[5], v[6], v[7]};
    const auto a = aurora::shrink2(p, q);
    const auto b = aurora::shrink2(q, p);
    if (a.a > 255 || a.r > 255 || a.g > 255 || a.b > 255 || a.r != b.r || a.b != b.b ||
        a.g != b.g || a.a != b.a)
        std::abort();
    return 0;
}
