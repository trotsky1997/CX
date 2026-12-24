// SPDX-License-Identifier: Apache-2.0
#include "capnp_local_promise_fanout.hpp"
#include <exception>
#include <new>
#include <utility>

namespace cx::model::capnp::rpc {
std::expected<std::vector<LocalPipelineId>,Error> LocalPromiseFanout::fanout(
    LocalPipelineId parent,std::span<const LocalPromiseFanoutContinuation> continuations){
    if(continuations.size()>max_children_)
        return std::unexpected(Error{ErrorCode::limit,"Local promise fanout child limit exceeded"});
    for(const auto& continuation:continuations)if(!continuation)
        return std::unexpected(Error{ErrorCode::failed,"Local promise fanout callback is empty"});
    if(continuations.empty())return std::vector<LocalPipelineId>{};

    auto owned=pipeline_.consume(parent);
    if(!owned)return std::unexpected(owned.error());
    if(owned->state!=QuestionState::fulfilled)
        return std::unexpected(Error{owned->state==QuestionState::cancelled?ErrorCode::cancelled:ErrorCode::failed,
            std::holds_alternative<std::string>(owned->value)?std::get<std::string>(owned->value):"Fanout parent was not fulfilled"});
    const auto* source=std::get_if<::cx::Buffer>(&owned->value);
    if(!source)return std::unexpected(Error{ErrorCode::failed,"Fanout parent has no owned response"});

    std::vector<LocalPipelineId> children;
    struct rollback {
        LocalPipeline& pipeline;std::vector<LocalPipelineId>& ids;bool committed=false;
        ~rollback(){
            if(committed)return;
            for(auto it=ids.rbegin();it!=ids.rend();++it){
                try{(void)pipeline.cancel(*it);(void)pipeline.consume(*it);}catch(...){}
            }
        }
    } cleanup{pipeline_,children};
    try{
        // Build every continuation's owned call before submitting any child.
        // A throwing/erroring callback cannot leave hidden queued work behind.
        std::vector<LocalPipelineCall> calls;calls.reserve(continuations.size());
        children.reserve(continuations.size());
        for(const auto& continuation:continuations){
            auto call=continuation(QuestionResult{QuestionState::fulfilled,source->clone()});
            if(!call)return std::unexpected(call.error());
            calls.push_back(std::move(*call));
        }
        for(auto& call:calls){
            auto child=pipeline_.submit(std::move(call));
            if(!child)return std::unexpected(child.error());
            children.push_back(*child);
        }
        cleanup.committed=true;
        return children;
    }catch(const std::bad_alloc&){
        return std::unexpected(Error{ErrorCode::limit,"Local promise fanout allocation failed"});
    }catch(const std::exception& error){
        return std::unexpected(Error{ErrorCode::failed,error.what()});
    }catch(...){
        return std::unexpected(Error{ErrorCode::failed,"Local promise fanout callback threw"});
    }
}
}
