#include "training_batch.hpp"
#include <algorithm>
#include <cstddef>
#include <stdexcept>
#include <utility>

namespace cx::tensor {
namespace {

std::size_t checked_product(std::size_t a, std::size_t b) {
    if (b != 0 && a > std::numeric_limits<std::size_t>::max() / b)
        throw std::length_error("training batch size overflow");
    return a * b;
}

} // namespace

TrainingBatch make_training_batch(
    std::span<const std::span<const std::int64_t>> sequences,
    TrainingBatchOptions options) {
    if (options.vocab_size == 0 || options.pad_id < 0 ||
        static_cast<std::uint64_t>(options.pad_id) >= options.vocab_size)
        throw std::invalid_argument("invalid vocabulary or padding ID");
    if (options.ignore_label < options.vocab_size)
        throw std::invalid_argument("ignore label overlaps vocabulary");

    std::size_t time = 0;
    for (auto sequence : sequences) {
        for (auto id : sequence) {
            if (id < 0 || static_cast<std::uint64_t>(id) >= options.vocab_size)
                throw std::invalid_argument("token ID outside vocabulary");
        }
        if (!sequence.empty()) time = std::max(time, sequence.size() - 1);
    }

    const auto count = checked_product(sequences.size(), time);
    const auto id_bytes = checked_product(count, sizeof(std::int64_t));
    const auto label_bytes = checked_product(count, sizeof(std::size_t));
    const auto length_bytes = checked_product(sequences.size(), sizeof(std::size_t));
    // Bound the combined logical storage of the three outputs.
    if (id_bytes > options.max_bytes ||
        label_bytes > options.max_bytes - id_bytes ||
        length_bytes > options.max_bytes - id_bytes - label_bytes)
        throw std::length_error("training batch exceeds byte limit");

    std::vector<std::int64_t> ids(count, options.pad_id);
    std::vector<std::size_t> labels(count, options.ignore_label);
    std::vector<std::size_t> lengths;
    lengths.reserve(sequences.size());
    for (std::size_t row = 0; row < sequences.size(); ++row) {
        auto sequence = sequences[row];
        const auto length = sequence.empty() ? 0 : sequence.size() - 1;
        lengths.push_back(length);
        const auto offset = row * time;
        for (std::size_t col = 0; col < length; ++col) {
            ids[offset + col] = sequence[col];
            labels[offset + col] = static_cast<std::size_t>(sequence[col + 1]);
        }
    }

    const cx::Bytes bytes{reinterpret_cast<const std::byte*>(ids.data()), id_bytes};
    auto tensor = Tensor::from_bytes(DType::i64, {sequences.size(), time},
                                     bytes, options.max_bytes);
    if (!tensor) throw std::runtime_error(tensor.error().message);
    return {std::move(tensor).value(), std::move(labels), std::move(lengths),
            sequences.size(), time};
}

} // namespace cx::tensor
