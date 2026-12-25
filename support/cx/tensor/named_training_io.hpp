// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cx/tensor/named_graph_training.hpp>
#include <cx/fs/atomic.hpp>
#include <cx/fs/ref.hpp>
#include <variant>

namespace cx::tensor {

// Optional filesystem consumer: link CX::Tensor and CX::CoreFS.
using NamedTrainingFileError = std::variant<checkpoint::Error,fs::AtomicWriteError,fs::ContentError>;
template<class T> using NamedTrainingFileResult=std::expected<T,NamedTrainingFileError>;
struct NamedTrainingFileLoadOptions {
    std::size_t max_image_bytes=default_max_bytes;
    checkpoint::LoadLimits tensor_limits{};
    gguf::Limits gguf_limits{};
};

// Serialize the complete current training state before touching the target.
// CoreFS stages and replaces the file; committed is not a crash-durability guarantee.
template<NamedAccumulatedTrainingState State>
NamedTrainingFileResult<fs::AtomicWriteReport> save_named_training_file(const cx::Path& path,
    const State& state,GgufWriteOptions options={}) {
    try {
        auto image=checkpoint_named_training(state,std::move(options));
        if(!image)return std::unexpected(NamedTrainingFileError{std::move(image.error())});
        auto written=fs::write_atomic(path,*image);
        if(!written)return std::unexpected(NamedTrainingFileError{std::move(written.error())});
        return *written;
    } catch(const std::bad_alloc&) {
        return std::unexpected(NamedTrainingFileError{checkpoint::Error{checkpoint::Error::Code::limit_exceeded,"Training file allocation failed"}});
    } catch(const std::length_error&) {
        return std::unexpected(NamedTrainingFileError{checkpoint::Error{checkpoint::Error::Code::limit_exceeded,"Training file size exceeds limits"}});
    }
}

namespace detail {
template<class State,class Loader>
NamedTrainingFileResult<State> load_named_training_file_impl(const cx::Path& path,
    NamedTrainingFileLoadOptions options,Loader&& loader) {
    try {
        const fs::FileRef file(path);
        auto image=file.bytes(io::ReadOptions{options.max_image_bytes});
        if(!image)return std::unexpected(NamedTrainingFileError{std::move(image.error())});
        auto result=loader(image->bytes(),options.tensor_limits,options.gguf_limits);
        if(!result)return std::unexpected(NamedTrainingFileError{std::move(result.error())});
        return std::move(*result);
    } catch(const std::bad_alloc&) {
        return std::unexpected(NamedTrainingFileError{checkpoint::Error{checkpoint::Error::Code::limit_exceeded,"Training file allocation failed"}});
    } catch(const std::length_error&) {
        return std::unexpected(NamedTrainingFileError{checkpoint::Error{checkpoint::Error::Code::limit_exceeded,"Training file size exceeds limits"}});
    }
}
} // namespace detail

inline NamedTrainingFileResult<training_checkpoint::RestoredAccumulatedAdamWGroup>
load_named_training_file(const cx::Path& path,std::span<const training_checkpoint::AdamWGroupEntryConfig> configs,
    OptimizerSchedule schedule,NamedTrainingFileLoadOptions options={}) {
    return detail::load_named_training_file_impl<training_checkpoint::RestoredAccumulatedAdamWGroup>(path,options,
        [&](cx::Bytes image,auto tensors,auto gguf_limits){
            return training_checkpoint::load_accumulated_adamw_group(image,configs,std::move(schedule),tensors,gguf_limits);
        });
}
inline NamedTrainingFileResult<training_checkpoint::RestoredAccumulatedMomentumGroup>
load_named_training_file(const cx::Path& path,std::span<const training_checkpoint::MomentumGroupEntryConfig> configs,
    OptimizerSchedule schedule,NamedTrainingFileLoadOptions options={}) {
    return detail::load_named_training_file_impl<training_checkpoint::RestoredAccumulatedMomentumGroup>(path,options,
        [&](cx::Bytes image,auto tensors,auto gguf_limits){
            return training_checkpoint::load_accumulated_momentum_group(image,configs,std::move(schedule),tensors,gguf_limits);
        });
}
inline NamedTrainingFileResult<training_checkpoint::RestoredAccumulatedRMSPropGroup>
load_named_training_file(const cx::Path& path,std::span<const training_checkpoint::RMSPropGroupEntryConfig> configs,
    OptimizerSchedule schedule,NamedTrainingFileLoadOptions options={}) {
    return detail::load_named_training_file_impl<training_checkpoint::RestoredAccumulatedRMSPropGroup>(path,options,
        [&](cx::Bytes image,auto tensors,auto gguf_limits){
            return training_checkpoint::load_accumulated_rmsprop_group(image,configs,std::move(schedule),tensors,gguf_limits);
        });
}

} // namespace cx::tensor
