#include <cx/test.hpp>
#include <array>

import aurora.image;

int main(int argc, char **argv) {
    return cx::scenario(argc, argv, "aurora::shrink2", [](const cx::json &sample) {
        auto pixel = [](const cx::json &v) -> aurora::Pixel {
            return {v.at(0), v.at(1), v.at(2), v.at(3)};
        };
        auto &pair = sample.at("pixels");
        auto y = aurora::shrink2(pixel(pair.at(0)), pixel(pair.at(1)));
        return std::array{y.r, y.g, y.b, y.a};
    });
}
