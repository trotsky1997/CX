#include <cx/test.hpp>
#include <vector>
import aurora.image;

int main(int argc, char **argv) {
    return cx::memory_scenario(
        argc, argv, "aurora::thumbnail",
        [](const cx::json &sample, std::pmr::memory_resource *memory) {
            std::pmr::vector<aurora::Pixel> row(memory);
            auto read = [](unsigned x, unsigned y) {
                return ((x + y) % 2u == 0) ? aurora::Pixel{255, 0, 0, 255}
                                           : aurora::Pixel{0, 0, 255, 0};
            };
            unsigned pixels = 0, mismatches = 0;
            auto emit = [&](unsigned, const auto &values) {
                for (const auto &p : values) {
                    ++pixels;
                    if (p.r != 255 || p.g != 0 || p.b != 0 || p.a != 128)
                        ++mismatches;
                }
            };
            if (!aurora::thumbnail(sample.at("input"), sample.at("output"), row, read, emit)) {
                return cx::json(nullptr);
            }
            return cx::json{{"pixels", pixels}, {"mismatches", mismatches}};
        });
}
