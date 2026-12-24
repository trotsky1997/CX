#pragma once

#include "tensor.hpp"
#include <optional>
#include <span>

namespace cx::tensor {

// Log-softmax returns an owning F32 tensor with the input shape and applies
// independently to each slice along axis. NaN in a non-empty slice makes the
// entire output slice NaN. Positive infinities share probability equally:
// their log probabilities are -log(count), and other entries are negative
// infinity. An all-negative-infinity slice is uniform, with every output equal
// to -log(width). A zero-width axis has no elements and produces an empty
// tensor of the input shape. Strided input layouts are supported.
Result<Tensor> log_softmax(TensorView input, std::size_t axis);

enum class EmptyNegativeLogLikelihoodPolicy { error, zero };

struct NegativeLogLikelihoodOptions {
    std::optional<std::size_t> ignored_id;
    EmptyNegativeLogLikelihoodPolicy empty_policy =
        EmptyNegativeLogLikelihoodPolicy::error;
};

struct NegativeLogLikelihoodResult {
    float value;
    // Gradient of the mean negative log likelihood with respect to the input
    // log probabilities. Ignored rows and all non-target classes have zero
    // gradient; each included target has gradient -1 / included_rows.
    Tensor gradient;
};

// Computes mean -log_probability[row, labels[row]] from rank-two F32 log
// probabilities. labels must contain one class ID per row. Rows whose label
// equals ignored_id are omitted from the mean and have zero gradient. Every
// other label must be less than the class count. If no rows remain, the
// configured empty policy returns either an error or a zero loss and gradient.
// Input values, including NaNs and infinities, are used as supplied; the loss
// follows IEEE arithmetic for the selected log-probability values.
Result<NegativeLogLikelihoodResult> negative_log_likelihood(
    TensorView log_probabilities,
    std::span<const std::size_t> labels,
    NegativeLogLikelihoodOptions options = {});

} // namespace cx::tensor
