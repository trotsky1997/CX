// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cx/tensor/named_sequence_resume.hpp>
#include <cx/tensor/named_training_io.hpp>
namespace cx::tensor {

template<NamedAccumulatedTrainingState State>
struct NamedSequenceResume { State trainer;NamedSequenceCursor cursor; };

// Same-file atomic replacement of the complete trainer and its cursor. The
// CoreFS write report confirms replacement, not power-loss durability.
template<NamedAccumulatedTrainingState State>
NamedTrainingFileResult<fs::AtomicWriteReport> save_named_sequence_resume_file(
    const cx::Path& path,const State& state,const NamedSequenceCursor& cursor,GgufWriteOptions options={}) {
    try {
        auto image=checkpoint_named_sequence_cursor(state,cursor,std::move(options));
        if(!image)return std::unexpected(NamedTrainingFileError{std::move(image.error())});
        auto written=fs::write_atomic(path,*image);
        if(!written)return std::unexpected(NamedTrainingFileError{std::move(written.error())});
        return *written;
    } catch(const std::bad_alloc&) {
        return std::unexpected(NamedTrainingFileError{checkpoint::Error{checkpoint::Error::Code::limit_exceeded,"Sequence resume file allocation failed"}});
    } catch(const std::length_error&) {
        return std::unexpected(NamedTrainingFileError{checkpoint::Error{checkpoint::Error::Code::limit_exceeded,"Sequence resume file size exceeds limits"}});
    }
}
namespace detail {
template<NamedAccumulatedTrainingState State,class Loader>
NamedTrainingFileResult<NamedSequenceResume<State>> load_sequence_resume_file_impl(
    const cx::Path& path,std::string_view dataset_id,std::size_t total,NamedTrainingFileLoadOptions options,Loader&& loader) {
    return load_named_training_file_impl<NamedSequenceResume<State>>(path,options,
        [&](cx::Bytes image,checkpoint::LoadLimits tensor_limits,gguf::Limits gguf_limits)->checkpoint::Result<NamedSequenceResume<State>> {
            auto cursor=read_named_sequence_cursor(image,dataset_id,total,gguf_limits);
            if(!cursor)return std::unexpected(cursor.error());
            auto state=loader(image,tensor_limits,gguf_limits);
            if(!state)return std::unexpected(state.error());
            if(cursor->completed_steps!=state->optimizer.step_count() || state->accumulator.microbatches())
                return cursor_error(checkpoint::Error::Code::invalid_format,"Sequence cursor and loaded trainer boundary differ");
            return NamedSequenceResume<State>{std::move(*state),std::move(*cursor)};
        });
}
}
inline NamedTrainingFileResult<NamedSequenceResume<training_checkpoint::RestoredAccumulatedAdamWGroup>>
load_named_sequence_resume_file(const cx::Path& path,std::string_view dataset_id,std::size_t total,
    std::span<const training_checkpoint::AdamWGroupEntryConfig> configs,OptimizerSchedule schedule,NamedTrainingFileLoadOptions options={}) {
    return detail::load_sequence_resume_file_impl<training_checkpoint::RestoredAccumulatedAdamWGroup>(path,dataset_id,total,options,
        [&](cx::Bytes image,auto tensors,auto gguf_limits){
            return training_checkpoint::load_accumulated_adamw_group(image,configs,std::move(schedule),tensors,gguf_limits);
        });
}
inline NamedTrainingFileResult<NamedSequenceResume<training_checkpoint::RestoredAccumulatedMomentumGroup>>
load_named_sequence_resume_file(const cx::Path& path,std::string_view dataset_id,std::size_t total,
    std::span<const training_checkpoint::MomentumGroupEntryConfig> configs,OptimizerSchedule schedule,NamedTrainingFileLoadOptions options={}) {
    return detail::load_sequence_resume_file_impl<training_checkpoint::RestoredAccumulatedMomentumGroup>(path,dataset_id,total,options,
        [&](cx::Bytes image,auto tensors,auto gguf_limits){
            return training_checkpoint::load_accumulated_momentum_group(image,configs,std::move(schedule),tensors,gguf_limits);
        });
}
inline NamedTrainingFileResult<NamedSequenceResume<training_checkpoint::RestoredAccumulatedRMSPropGroup>>
load_named_sequence_resume_file(const cx::Path& path,std::string_view dataset_id,std::size_t total,
    std::span<const training_checkpoint::RMSPropGroupEntryConfig> configs,OptimizerSchedule schedule,NamedTrainingFileLoadOptions options={}) {
    return detail::load_sequence_resume_file_impl<training_checkpoint::RestoredAccumulatedRMSPropGroup>(path,dataset_id,total,options,
        [&](cx::Bytes image,auto tensors,auto gguf_limits){
            return training_checkpoint::load_accumulated_rmsprop_group(image,configs,std::move(schedule),tensors,gguf_limits);
        });
}
} // namespace cx::tensor
