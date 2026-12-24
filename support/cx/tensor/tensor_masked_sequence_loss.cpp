// SPDX-License-Identifier: Apache-2.0
#include "tensor_masked_sequence_loss.hpp"
#include "cpu_detail.hpp"
#include <algorithm>

namespace cx::tensor {
Result<MaskedSequenceLoss> masked_sequence_cross_entropy(TensorView logits,
    std::span<const std::size_t> labels, std::span<const std::uint8_t> mask,
    CrossEntropyOptions options) {
    return detail::guard([&]() -> Result<MaskedSequenceLoss> {
        if (auto status = detail::f32_view(logits); !status)
            return std::unexpected(status.error());
        const auto& shape = logits.shape();
        if (shape.size() != 3 || !shape[2])
            return detail::fail(ErrorCode::invalid_shape, "Sequence logits require [batch,time,classes]");
        const auto rows = elements(Shape{shape[0], shape[1]});
        if (!rows) return std::unexpected(rows.error());
        if (labels.size() != *rows || (!mask.empty() && mask.size() != *rows))
            return detail::fail(ErrorCode::incompatible_shape, "Sequence labels or mask shape differs");
        const auto classes = shape[2];
        std::vector<std::size_t> normalized(*rows);
        std::size_t active = 0;
        for (std::size_t i = 0; i < *rows; ++i) {
            if (!mask.empty() && mask[i] > 1)
                return detail::fail(ErrorCode::invalid_data, "Sequence mask requires zero or one");
            const auto label = labels[i];
            if ((!mask.empty() && mask[i] == 0) || (options.ignored_id && label == *options.ignored_id)) {
                normalized[i] = classes;
                continue;
            }
            if (label >= classes)
                return detail::fail(ErrorCode::index, "Sequence label is outside classes");
            normalized[i] = label;
            ++active;
        }
        auto packed = pack(logits);
        if (!packed) return std::unexpected(packed.error());
        auto flat_layout = reshape(packed->layout(), {*rows,classes});
        if (!flat_layout) return std::unexpected(flat_layout.error());
        options.ignored_id = classes;
        auto result = cross_entropy(TensorView{*flat_layout,packed->view().storage},
                                     normalized,options);
        if (!result) return std::unexpected(result.error());
        auto gradient = Tensor::from_bytes(DType::f32,shape,result->gradient.view().storage);
        if (!gradient) return std::unexpected(gradient.error());
        return MaskedSequenceLoss{result->value,std::move(*gradient),active};
    });
}

Result<MaskedSequenceLoss> masked_sequence_cross_entropy(TensorView logits,
    const TrainingBatch& batch, CrossEntropyOptions options) {
    return detail::guard([&]() -> Result<MaskedSequenceLoss> {
        const auto& shape = logits.shape();
        if (shape.size() != 3 || shape[0] != batch.batch_size || shape[1] != batch.time ||
            batch.lengths.size() != batch.batch_size)
            return detail::fail(ErrorCode::incompatible_shape, "Logits and training batch differ");
        auto rows = elements(Shape{batch.batch_size,batch.time});
        if (!rows) return std::unexpected(rows.error());
        if (batch.labels.size() != *rows)
            return detail::fail(ErrorCode::invalid_shape, "Training batch label count differs");
        std::vector<std::uint8_t> mask(*rows);
        for (std::size_t b = 0; b < batch.batch_size; ++b) {
            if (batch.lengths[b] > batch.time)
                return detail::fail(ErrorCode::invalid_shape, "Training batch length exceeds time");
            if (batch.lengths[b])
                std::fill_n(mask.begin() + b*batch.time,batch.lengths[b],std::uint8_t{1});
        }
        return masked_sequence_cross_entropy(logits,batch.labels,mask,options);
    });
}
} // namespace cx::tensor
