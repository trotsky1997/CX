// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cx/tensor/named_graph_training.hpp>
#include <charconv>
namespace cx::tensor {
struct NamedSequenceCursor {
    std::string dataset_id;
    std::size_t total_microbatches,next_microbatch,completed_steps,microbatches_per_update;
};
namespace detail {
inline constexpr std::string_view cursor_prefix="cx.training.sequence_cursor.";
inline constexpr std::string_view cursor_schema="cx.training.sequence_cursor/1";
inline bool valid_sequence_cursor(const NamedSequenceCursor& c) {
    return !c.dataset_id.empty() && c.next_microbatch<=c.total_microbatches && c.microbatches_per_update>0;
}
inline auto cursor_error(checkpoint::Error::Code code,std::string message) {
    return std::unexpected(checkpoint::Error{code,std::move(message)});
}
}
template<NamedAccumulatedTrainingState State>
Result<NamedSequenceEpochReport> run_named_sequence_epoch_from_cursor(State& state,
    NamedSequenceCursor& cursor,std::string_view dataset_id,std::span<const NamedSequenceMicrobatch> full_batches,
    std::optional<double> max_norm={},std::stop_token stop={}) {
    if(!detail::valid_sequence_cursor(cursor) || cursor.dataset_id!=dataset_id ||
        cursor.total_microbatches!=full_batches.size() || cursor.completed_steps!=state.optimizer.step_count() ||
        state.accumulator.microbatches())
        return std::unexpected(Error{ErrorCode::invalid_data,"Sequence cursor does not match committed trainer boundary"});
    auto report=run_named_sequence_epoch(state,full_batches.subspan(cursor.next_microbatch),
        cursor.microbatches_per_update,max_norm,stop);
    if(!report)return std::unexpected(report.error());
    cursor.next_microbatch+=report->next_microbatch;
    cursor.completed_steps=state.optimizer.step_count();
    return report;
}
template<NamedAccumulatedTrainingState State>
checkpoint::Result<cx::Buffer> checkpoint_named_sequence_cursor(const State& state,
    const NamedSequenceCursor& cursor,GgufWriteOptions options={}) {
    try {
        using Code=checkpoint::Error::Code;
        if(!detail::valid_sequence_cursor(cursor) || cursor.completed_steps!=state.optimizer.step_count() ||
            state.accumulator.microbatches())
            return detail::cursor_error(Code::invalid_argument,"Sequence cursor does not match committed trainer boundary");
        for(const auto& entry:options.string_metadata)if(entry.key.starts_with(detail::cursor_prefix))
            return detail::cursor_error(Code::invalid_argument,"Sequence cursor metadata keys are reserved");
        const auto put=[&](std::string_view key,std::string value){
            options.string_metadata.push_back({std::string(detail::cursor_prefix)+std::string(key),std::move(value)});
        };
        put("format",std::string(detail::cursor_schema));put("dataset_id",cursor.dataset_id);
        put("total",std::to_string(cursor.total_microbatches));put("next",std::to_string(cursor.next_microbatch));
        put("step",std::to_string(cursor.completed_steps));put("window",std::to_string(cursor.microbatches_per_update));
        return checkpoint_named_training(state,std::move(options));
    } catch(const std::bad_alloc&) {
        return detail::cursor_error(checkpoint::Error::Code::limit_exceeded,"Sequence cursor allocation failed");
    } catch(const std::length_error&) {
        return detail::cursor_error(checkpoint::Error::Code::limit_exceeded,"Sequence cursor size exceeds limits");
    }
}
inline checkpoint::Result<NamedSequenceCursor> read_named_sequence_cursor(cx::Bytes image,
    std::string_view expected_dataset_id,std::size_t expected_total,gguf::Limits limits={}) {
    try {
        using Code=checkpoint::Error::Code;
        auto doc=gguf::read(image,limits);if(!doc)return detail::cursor_error(Code::invalid_format,doc.error().message);
        const auto get=[&](std::string_view suffix)->checkpoint::Result<std::string_view> {
            const std::string key=std::string(detail::cursor_prefix)+std::string(suffix);
            const std::string* value=nullptr;
            for(const auto& entry:doc->metadata)if(entry.key==key) {
                if(value || entry.type!=8 || !(value=std::get_if<std::string>(&entry.value)))
                    return detail::cursor_error(Code::invalid_format,"Invalid sequence cursor metadata");
            }
            if(!value)return detail::cursor_error(Code::invalid_format,"Missing sequence cursor metadata");
            return std::string_view(*value);
        };
        auto format=get("format"),dataset=get("dataset_id"),total=get("total"),next=get("next"),step=get("step"),window=get("window");
        if(!format || !dataset || !total || !next || !step || !window || *format!=detail::cursor_schema)
            return detail::cursor_error(Code::invalid_format,"Invalid sequence cursor schema");
        NamedSequenceCursor cursor{std::string(*dataset),0,0,0,0};
        const auto number=[](std::string_view text,std::size_t& value) {
            auto parsed=std::from_chars(text.data(),text.data()+text.size(),value);
            return parsed.ec==std::errc{} && parsed.ptr==text.data()+text.size();
        };
        if(!number(*total,cursor.total_microbatches) || !number(*next,cursor.next_microbatch) ||
            !number(*step,cursor.completed_steps) || !number(*window,cursor.microbatches_per_update) ||
            !detail::valid_sequence_cursor(cursor) || cursor.dataset_id!=expected_dataset_id ||
            cursor.total_microbatches!=expected_total)
            return detail::cursor_error(Code::invalid_format,"Sequence cursor dataset or numeric metadata differs");
        return cursor;
    } catch(const std::bad_alloc&) {
        return detail::cursor_error(checkpoint::Error::Code::limit_exceeded,"Sequence cursor allocation failed");
    } catch(const std::length_error&) {
        return detail::cursor_error(checkpoint::Error::Code::limit_exceeded,"Sequence cursor size exceeds limits");
    }
}
} // namespace cx::tensor
