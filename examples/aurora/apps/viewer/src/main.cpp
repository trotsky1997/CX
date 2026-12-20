#include <cstdio>
import aurora.image;
import aurora.lut;

int main() {
    std::puts("aurora / alpha preview");
    for (int y = -5; y <= 5; ++y) {
        for (int x = -18; x <= 18; ++x) {
            auto sample = [y](int t) -> aurora::Pixel {
                const int v = 260 - (t * t + 9 * y * y);
                return {255, 0, 0, v < 0 ? 0u : v > 255 ? 255u : unsigned(v)};
            };
            auto p = aurora::shrink2(sample(x), sample(x + 1));
            std::putchar(aurora::shade(p.a));
        }
        std::putchar('\n');
    }
}
