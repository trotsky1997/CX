#include <print>
import aurora.image;

int main() {
    auto pixel = aurora::shrink2({255, 0, 0, 255}, {0, 0, 255, 0});
    std::println("({}, {}, {}, {})", pixel.r, pixel.g, pixel.b, pixel.a);
}
