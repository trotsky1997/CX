#pragma once

#include "tensor.hpp"
#include <cstdint>
#include <limits>
#include <span>
#include <vector>

namespace cx::tensor {

struct TrainingBatchOptions {
    std::size_t vocab_size = 0;
    std::int64_t pad_id = 0;
    std::size_t ignore_label = std::numeric_limits<std::size_t>::max();
    std::size_t max_bytes = default_max_bytes;
};

struct TrainingBatch {
    Tensor input_ids;                    // I64, shape [batch, time]
    std::vector<std::size_t> labels;     // Row-major, same shape as input_ids
    std::vector<std::size_t> lengths;    // Number of supervised positions per row
    std::size_t batch_size;
    std::size_t time;
};

// Each sequence contains the original tokens, including any desired EOS.
// A sequence of N tokens contributes max(N - 1, 0) input/label pairs.
// Rows are right-padded. Padding labels use ignore_label, even when pad_id
// also appears as a real token. lengths can be used to construct attention masks.
// All tokens must be in [0, vocab_size). ignore_label must be outside that range.
// The returned batch owns all its data. Empty batches and zero-length rows are
// supported. Invalid arguments throw std::invalid_argument, size limits throw
// std::length_error, and tensor allocation errors propagate from Tensor.
TrainingBatch make_training_batch(
    std::span<const std::span<const std::int64_t>> sequences,
    TrainingBatchOptions options);

} // namespace cx::tensor
