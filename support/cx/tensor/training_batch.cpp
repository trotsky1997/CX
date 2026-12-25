#include "training_batch.hpp"
#include "cpu_detail.hpp"
#include <algorithm>
#include <cstddef>
#include <cstring>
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

Result<Tensor> training_batch_supervision_mask(const TrainingBatch& batch,std::size_t max_bytes) {
    return detail::guard([&]() -> Result<Tensor> {
        const Shape expected{batch.batch_size,batch.time};
        if (batch.input_ids.dtype()!=DType::i64 || batch.input_ids.shape()!=expected ||
            batch.lengths.size()!=batch.batch_size)
            return detail::fail(ErrorCode::invalid_shape,"Training batch metadata differs");
        auto count=elements(expected);if (!count) return std::unexpected(count.error());
        if (batch.labels.size()!=*count)
            return detail::fail(ErrorCode::invalid_shape,"Training batch label count differs");
        for (const auto length:batch.lengths)
            if (length>batch.time) return detail::fail(ErrorCode::invalid_shape,"Training batch length exceeds time");
        auto result=Tensor::allocate(DType::u8,expected,max_bytes);
        if (!result) return std::unexpected(result.error());
        auto storage=result->view().storage;
        std::fill(storage.begin(),storage.end(),std::byte{0});
        for (std::size_t b=0;b<batch.batch_size;++b)
            if (batch.lengths[b])
                std::fill_n(storage.begin()+b*batch.time,batch.lengths[b],std::byte{1});
        return result;
    });
}

Result<std::vector<std::int64_t>> training_batch_token_indices(const TrainingBatch& batch,
    std::size_t max_bytes) {
    return detail::guard([&]() -> Result<std::vector<std::int64_t>> {
        const Shape shape{batch.batch_size,batch.time};
        if (batch.input_ids.dtype()!=DType::i64 || batch.input_ids.shape()!=shape ||
            batch.lengths.size()!=batch.batch_size)
            return detail::fail(ErrorCode::invalid_shape,"Training batch metadata differs");
        auto count=elements(shape);if (!count) return std::unexpected(count.error());
        if (batch.labels.size()!=*count)
            return detail::fail(ErrorCode::invalid_shape,"Training batch label count differs");
        for (const auto length:batch.lengths)
            if (length>batch.time) return detail::fail(ErrorCode::invalid_shape,"Training batch length exceeds time");
        if (*count>max_bytes/sizeof(std::int64_t))
            return detail::fail(ErrorCode::allocation,"Training batch token indices exceed byte limit");
        const auto view=batch.input_ids.view();
        if (auto checked=detail::view_status(view); !checked) return std::unexpected(checked.error());
        std::vector<std::int64_t> tokens;tokens.reserve(*count);
        for (std::size_t k=0;k<*count;++k) {
            auto offset=locate(view.layout,index_from_linear(shape,k),view.storage.size());
            if (!offset) return std::unexpected(offset.error());
            std::int64_t token;
            std::memcpy(&token,view.storage.data()+*offset,sizeof(token));
            if (token<0) return detail::fail(ErrorCode::index,"Training batch token must be nonnegative");
            tokens.push_back(token);
        }
        return tokens;
    });
}

Result<Tensor> training_batch_attention_mask(const TrainingBatch& batch,AttentionMaskOptions options) {
    return detail::guard([&]() -> Result<Tensor> {
        const Shape shape{batch.batch_size,batch.time};
        if (batch.input_ids.dtype()!=DType::i64 || batch.input_ids.shape()!=shape ||
            batch.lengths.size()!=batch.batch_size)
            return detail::fail(ErrorCode::invalid_shape,"Training batch metadata differs");
        auto count=elements(shape);if (!count) return std::unexpected(count.error());
        if (batch.labels.size()!=*count)
            return detail::fail(ErrorCode::invalid_shape,"Training batch label count differs");
        for (const auto length:batch.lengths)
            if (length>batch.time) return detail::fail(ErrorCode::invalid_shape,"Training batch length exceeds time");
        if (options.window && !*options.window)
            return detail::fail(ErrorCode::invalid_data,"Attention mask window must be positive");
        if (batch.time && options.causal_offset>std::numeric_limits<std::size_t>::max()-(batch.time-1))
            return detail::fail(ErrorCode::overflow,"Attention mask query position overflows");
        return make_attention_mask(batch.lengths,batch.lengths,batch.time,batch.time,options);
    });
}

} // namespace cx::tensor
