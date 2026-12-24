#include "../support/cx/gpui/cpu_scene_rgba.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <string>

namespace {
using namespace cx::gpui;

int failures = 0;
void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "line %d: %s\n", line, expression);
        ++failures;
    }
}
#define CHECK(expr) check(bool(expr), #expr, __LINE__)

bool pixel_is(const Image& image, unsigned x, unsigned y, Color c) {
    if (x >= image.width || y >= image.height) return false;
    const auto i = (std::size_t(y) * image.width + x) * 4;
    return i + 3 < image.rgba.size() &&
        std::to_integer<unsigned>(image.rgba[i]) == c.r &&
        std::to_integer<unsigned>(image.rgba[i + 1]) == c.g &&
        std::to_integer<unsigned>(image.rgba[i + 2]) == c.b &&
        std::to_integer<unsigned>(image.rgba[i + 3]) == c.a;
}

void test_clips() {
    Scene scene;
    ImageStore images;
    Image out{};
    std::string error;
    const Color black{0, 0, 0, 255}, red{255, 0, 0, 255}, green{0, 255, 0, 255};
    CHECK(scene.push_clip({1, 0, 3, 3}));
    CHECK(scene.push_clip({2, 1, 3, 1}));
    CHECK(scene.rect({{0, 0, 5, 3}, red}));
    CHECK(scene.pop_clip());
    CHECK(scene.rect({{1, 2, 1, 1}, green}));
    CHECK(scene.pop_clip());
    CHECK(render_cpu_scene_rgba(scene, images, 5, 3, black, out, error));
    CHECK(error.empty());
    CHECK(out.width == 5 && out.height == 3 && out.rgba.size() == 60);
    for (unsigned y = 0; y < 3; ++y)
        for (unsigned x = 0; x < 5; ++x)
            CHECK(pixel_is(out, x, y, y == 1 && x >= 2 && x < 4 ? red :
                           y == 2 && x == 1 ? green : black));
}

void test_scaled_image() {
    const std::array<std::byte, 8> pixels{
        std::byte{255}, std::byte{0}, std::byte{0}, std::byte{255},
        std::byte{0}, std::byte{0}, std::byte{255}, std::byte{128}};
    ImageStore images;
    const auto id = images.insert(2, 1, pixels);
    CHECK(id.has_value());
    if (!id) return;
    Scene scene;
    CHECK(scene.push_clip({1, 0, 3, 2}));
    CHECK(scene.image({{0, 0, 4, 2}, *id, 1}));
    CHECK(scene.pop_clip());
    Image out{};
    std::string error;
    CHECK(render_cpu_scene_rgba(scene, images, 4, 2, {255, 255, 255, 255}, out, error));
    for (unsigned y = 0; y < 2; ++y) {
        CHECK(pixel_is(out, 0, y, {255, 255, 255, 255}));
        CHECK(pixel_is(out, 1, y, {255, 0, 0, 255}));
        CHECK(pixel_is(out, 2, y, {127, 127, 255, 255}));
        CHECK(pixel_is(out, 3, y, {127, 127, 255, 255}));
    }
}

void test_alpha_and_fractional_bounds() {
    Scene scene;
    ImageStore images;
    Image out{};
    std::string error;
    CHECK(scene.rect({{0.5f, 0, 1, 1}, {255, 0, 0, 128}}));
    CHECK(scene.rect({{0, 0, 1, 1}, {0, 0, 255, 128}}));
    CHECK(render_cpu_scene_rgba(scene, images, 2, 1, {0, 0, 0, 0}, out, error));
    CHECK(pixel_is(out, 0, 0, {85, 0, 170, 192}));
    CHECK(pixel_is(out, 1, 0, {0, 0, 0, 0}));
}

void test_failure_preserves_output() {
    ImageStore images;
    Image out{};
    std::string error;
    Scene empty_scene;
    CHECK(render_cpu_scene_rgba(empty_scene, images, 1, 1, {1, 2, 3, 4}, out, error));
    Scene text;
    CHECK(text.text({{0, 0}, "hello", {0, 0, 0, 255}, 14}));
    CHECK(!render_cpu_scene_rgba(text, images, 2, 2, {}, out, error));
    CHECK(!error.empty());
    CHECK(out.width == 1 && out.height == 1 && pixel_is(out, 0, 0, {1, 2, 3, 4}));
    Scene rounded;
    CHECK(rounded.rect({{0, 0, 1, 1}, {}, 1}));
    CHECK(!render_cpu_scene_rgba(rounded, images, 1, 1, {}, out, error));
    Scene missing;
    CHECK(missing.image({{0, 0, 1, 1}, 42, 1}));
    CHECK(!render_cpu_scene_rgba(missing, images, 1, 1, {}, out, error));
    Scene incomplete;
    CHECK(incomplete.push_clip({0, 0, 1, 1}));
    CHECK(!render_cpu_scene_rgba(incomplete, images, 1, 1, {}, out, error));
    CHECK(!render_cpu_scene_rgba(empty_scene, images, 0, 1, {}, out, error));
    CHECK(!render_cpu_scene_rgba(empty_scene, images, 2, 2, {}, out, error,3));
    CHECK(error=="Output exceeds the CPU scene pixel limit");
    Scene invalid;
    CHECK(invalid.rect({{0, 0, std::numeric_limits<float>::infinity(), 1}, {}}));
    CHECK(!render_cpu_scene_rgba(invalid, images, 1, 1, {}, out, error));
    CHECK(out.width == 1 && out.height == 1 && pixel_is(out, 0, 0, {1, 2, 3, 4}));
}
} // namespace

int main() {
    test_clips();
    test_scaled_image();
    test_alpha_and_fractional_bounds();
    test_failure_preserves_output();
    return failures ? 1 : 0;
}
