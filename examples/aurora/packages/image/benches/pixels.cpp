#include <cstdio>
import aurora.image;
int main() {
    unsigned checksum = 0;
    for (unsigned i = 0; i < 3000000u; ++i) {
        auto p = aurora::shrink2({i % 256u, 0, 0, 255}, {0, 0, 255, (i * 17u) % 256u});
        checksum += p.r + p.b;
    }
    std::printf("%u\n", checksum);
    return checksum ? 0 : 1;
}
