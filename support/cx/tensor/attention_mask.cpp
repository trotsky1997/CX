#include "attention_mask.hpp"

#include <array>
#include <limits>
#include <stdexcept>
#include <utility>

namespace cx::tensor {

Result<Tensor> make_attention_mask(
    std::span<const std::size_t> query_lengths,
    std::span<const std::size_t> key_lengths,
    std::size_t queries, std::size_t keys,
    AttentionMaskOptions options) {
    if (query_lengths.size() != key_lengths.size())
        throw std::invalid_argument("attention mask batch lengths differ");
    if (options.window && *options.window == 0)
        throw std::invalid_argument("attention mask window must be positive");
    if (queries != 0 && options.causal_offset >
            std::numeric_limits<std::size_t>::max() - (queries - 1))
        throw std::invalid_argument("attention mask query position overflows");
    for (std::size_t b = 0; b < query_lengths.size(); ++b) {
        if (query_lengths[b] > queries || key_lengths[b] > keys)
            throw std::invalid_argument("attention mask length exceeds dimension");
    }

    auto result = Tensor::allocate(DType::f32,
        {query_lengths.size(), 1, queries, keys}, options.max_bytes);
    if (!result) return std::unexpected(result.error());
    Tensor mask = std::move(result).value();
    auto output = mask.view();
    constexpr float excluded = -std::numeric_limits<float>::infinity();

    for (std::size_t b = 0; b < query_lengths.size(); ++b) {
        for (std::size_t q = 0; q < queries; ++q) {
            const std::size_t position = options.causal_offset + q;
            for (std::size_t k = 0; k < keys; ++k) {
                bool allowed = q < query_lengths[b] && k < key_lengths[b];
                if (allowed && options.causal && k > position)
                    allowed = false;
                if (allowed && options.window) {
                    const std::size_t distance = k > position
                        ? k - position : position - k;
                    allowed = distance < *options.window;
                }
                const std::array<std::size_t, 4> index{b, 0, q, k};
                auto written = write_f32(output, index, allowed ? 0.0f : excluded);
                if (!written) return std::unexpected(written.error());
            }
        }
    }
    return mask;
}

} // namespace cx::tensor
