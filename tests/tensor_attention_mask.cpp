#include <cx/tensor/attention_mask.hpp>

#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <stdexcept>

namespace {

using namespace cx::tensor;

void require(bool condition) {
    if (!condition) throw std::runtime_error("attention mask test failed");
}

float at(const Tensor& mask, std::size_t b, std::size_t q, std::size_t k) {
    const std::array<std::size_t, 4> index{b, 0, q, k};
    auto result = read_f32(mask.view(), index);
    require(static_cast<bool>(result));
    return result.value();
}

void check_entry(const Tensor& mask, std::size_t b, std::size_t q,
                 std::size_t k, bool allowed) {
    const float value = at(mask, b, q, k);
    if (allowed) require(value == 0.0f);
    else require(std::isinf(value) && std::signbit(value));
}

void test_lengths_and_causal_window() {
    const std::array<std::size_t, 2> queries{3, 1};
    const std::array<std::size_t, 2> keys{5, 2};
    AttentionMaskOptions options;
    options.causal = true;
    options.causal_offset = 2;
    options.window = 2;
    auto result = make_attention_mask(queries, keys, 3, 5, options);
    require(static_cast<bool>(result));
    const Tensor& mask = result.value();
    require(mask.dtype() == DType::f32);
    require(mask.shape() == Shape{2, 1, 3, 5});
    for (std::size_t b = 0; b < 2; ++b) {
        for (std::size_t q = 0; q < 3; ++q) {
            for (std::size_t k = 0; k < 5; ++k) {
                const bool allowed = q < queries[b] && k < keys[b] &&
                    k <= q + 2 && k >= q + 1;
                check_entry(mask, b, q, k, allowed);
            }
        }
    }
}

void test_unrestricted_and_symmetric() {
    const std::array<std::size_t, 1> lengths{3};
    auto full = make_attention_mask(lengths, lengths, 3, 3);
    require(static_cast<bool>(full));
    for (std::size_t q = 0; q < 3; ++q)
        for (std::size_t k = 0; k < 3; ++k)
            check_entry(full.value(), 0, q, k, true);
    AttentionMaskOptions options;
    options.window = 2;
    auto local = make_attention_mask(lengths, lengths, 3, 3, options);
    require(static_cast<bool>(local));
    for (std::size_t q = 0; q < 3; ++q)
        for (std::size_t k = 0; k < 3; ++k)
            check_entry(local.value(), 0, q, k, q > k ? q - k < 2 : k - q < 2);
}

void test_empty_and_excluded() {
    const std::array<std::size_t, 1> zero{0};
    const std::array<std::size_t, 1> two{2};
    auto empty = make_attention_mask(zero, two, 0, 2);
    require(static_cast<bool>(empty));
    require(empty.value().shape() == Shape{1, 1, 0, 2});
    auto excluded = make_attention_mask(two, zero, 2, 2);
    require(static_cast<bool>(excluded));
    for (std::size_t q = 0; q < 2; ++q)
        for (std::size_t k = 0; k < 2; ++k)
            check_entry(excluded.value(), 0, q, k, false);
}

void test_arguments() {
    const std::array<std::size_t, 1> two{2};
    AttentionMaskOptions options;
    options.window = 0;
    bool rejected = false;
    try { (void)make_attention_mask(two, two, 2, 2, options); }
    catch (const std::invalid_argument&) { rejected = true; }
    require(rejected);
    options.window.reset();
    options.causal_offset = std::numeric_limits<std::size_t>::max();
    rejected = false;
    try { (void)make_attention_mask(two, two, 2, 2, options); }
    catch (const std::invalid_argument&) { rejected = true; }
    require(rejected);
    rejected = false;
    try { (void)make_attention_mask(two, two, 1, 2); }
    catch (const std::invalid_argument&) { rejected = true; }
    require(rejected);
}

} // namespace

int main() {
    test_lengths_and_causal_window();
    test_unrestricted_and_symmetric();
    test_empty_and_excluded();
    test_arguments();
}
