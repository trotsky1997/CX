#include <cstdio>
import aurora.image;

int main() {
    auto p = aurora::shrink2({255, 0, 0, 255}, {0, 0, 255, 0});
    std::printf("[%u,%u,%u,%u]\n", p.r, p.g, p.b, p.a);
}
