// SPDX-License-Identifier: Apache-2.0
#include "tensor_masked_sequence_loss.hpp"
#include "cpu_detail.hpp"
#include <algorithm>

namespace cx::tensor {
Result<std::vector<std::uint8_t>> sequence_mask_values(TensorView mask, const Shape& expected) {
    return detail::guard([&]() -> Result<std::vector<std::uint8_t>> {
        if (mask.dtype() != DType::u8) return detail::fail(ErrorCode::dtype, "Sequence mask requires U8");
        if (expected.size() != 2 || mask.shape() != expected)
            return detail::fail(ErrorCode::incompatible_shape, "Sequence mask shape differs");
        auto bytes = required_bytes(mask.layout);
        if (!bytes) return std::unexpected(bytes.error());
        if (*bytes > mask.storage.size()) return detail::fail(ErrorCode::bounds, "Sequence mask layout exceeds storage");
        auto count = elements(expected);
        if (!count) return std::unexpected(count.error());
        std::vector<std::uint8_t> result;
        result.reserve(*count);
        for (std::size_t k = 0; k < *count; ++k) {
            auto offset = locate(mask.layout, index_from_linear(expected,k), mask.storage.size());
            if (!offset) return std::unexpected(offset.error());
            auto byte = std::to_integer<std::uint8_t>(mask.storage[*offset]);
            if (byte > 1) return detail::fail(ErrorCode::invalid_data, "Sequence mask requires zero or one");
            result.push_back(byte);
        }
        return result;
    });
}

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

Result<MaskedSequenceLoss> masked_sequence_cross_entropy_with_mask(TensorView logits,
    std::span<const std::size_t> labels,TensorView mask,CrossEntropyOptions options) {
    return detail::guard([&]() -> Result<MaskedSequenceLoss> {
        const auto& shape=logits.shape();
        if(shape.size()!=3 || !shape[2])
            return detail::fail(ErrorCode::invalid_shape,"Sequence logits require [batch,time,classes]");
        auto values=sequence_mask_values(mask,Shape{shape[0],shape[1]});
        if(!values)return std::unexpected(values.error());
        return masked_sequence_cross_entropy(logits,labels,*values,options);
    });
}
Result<MaskedSequenceLoss> masked_sequence_cross_entropy(TensorView logits,
    const TrainingBatch& batch, CrossEntropyOptions options) {
    return detail::guard([&]() -> Result<MaskedSequenceLoss> {
        const auto& shape = logits.shape();
        if (shape.size() != 3 || shape[0] != batch.batch_size || shape[1] != batch.time)
            return detail::fail(ErrorCode::incompatible_shape, "Logits and training batch differ");
        // Use the actual TrainingBatch metadata contract and owning mask
        // rather than a second, less strict reconstruction of padding.
        auto mask=training_batch_supervision_mask(batch);
        if(!mask)return std::unexpected(mask.error());
        return masked_sequence_cross_entropy_with_mask(logits,batch.labels,mask->view(),options);
    });
}

} // namespace cx::tensor
