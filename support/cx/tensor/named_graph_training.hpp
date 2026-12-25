// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cx/tensor/training_checkpoint.hpp>
#include <cx/tensor/training_step.hpp>
#include <cx/tensor/tensor_masked_sequence_loss.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <string_view>

namespace cx::tensor {

// Bind owned checkpoint parameters to a particular graph's input nodes by name.
// No external binding may override the owned parameter.
struct NamedParameterNode { std::string_view name; NodeId node; };
struct NamedTrainingReceipt {
    std::size_t completed_steps,microbatches,total_weight;
    float learning_rate;
    std::optional<double> pre_clip_norm;
    double clip_scale;
};

template<class State>
concept NamedAccumulatedTrainingState =
    std::is_same_v<State,training_checkpoint::RestoredAccumulatedAdamWGroup> ||
    std::is_same_v<State,training_checkpoint::RestoredAccumulatedMomentumGroup> ||
    std::is_same_v<State,training_checkpoint::RestoredAccumulatedRMSPropGroup>;

namespace detail {
template<class State,class Config,class Optimizer,class Group,class Factory>
Result<State> create_named_training_state(std::vector<checkpoint::NamedTensor> parameters,
    std::span<const Config> configs,OptimizerSchedule schedule,Factory&& create) {
    try {
        if(configs.empty() || configs.size()!=parameters.size())
            return std::unexpected(Error{ErrorCode::invalid_shape,"Named trainer parameter count differs"});
        std::vector<Optimizer> optimizers;optimizers.reserve(configs.size());
        std::vector<checkpoint::NamedTensor> ordered;ordered.reserve(configs.size());
        std::vector<bool> used(parameters.size(),false);
        for(const auto& config:configs) {
            const auto matches=[&](const auto& p){return p.name==config.name;};
            const auto found=std::find_if(parameters.begin(),parameters.end(),matches);
            if(config.name.empty() || found==parameters.end() ||
                std::count_if(parameters.begin(),parameters.end(),matches)!=1)
                return std::unexpected(Error{ErrorCode::invalid_data,"Named trainer configuration name differs"});
            const auto index=static_cast<std::size_t>(found-parameters.begin());
            if(used[index])return std::unexpected(Error{ErrorCode::invalid_data,"Named trainer duplicate configuration name"});
            auto optimizer=create(found->tensor.view(),config);
            if(!optimizer)return std::unexpected(optimizer.error());
            used[index]=true;optimizers.push_back(std::move(*optimizer));
        }
        // All names and optimizer state have been validated before moving owners.
        for(const auto& config:configs) {
            auto found=std::find_if(parameters.begin(),parameters.end(),[&](const auto& p){return p.name==config.name;});
            ordered.push_back(std::move(*found));
        }
        auto group=Group::from_optimizers(std::move(optimizers),std::move(schedule));
        if(!group)return std::unexpected(group.error());
        return State{std::move(*group),std::move(ordered),WeightedGradientAccumulator{}};
    } catch(const std::bad_alloc&) {
        return std::unexpected(Error{ErrorCode::allocation,"Named trainer allocation failed"});
    } catch(const std::length_error&) {
        return std::unexpected(Error{ErrorCode::allocation,"Named trainer allocation exceeds container limits"});
    }
}
} // namespace detail

// Fresh zero-step named trainer, with owning parameters reordered by explicit
// config names. Unlike loading a checkpoint, no serialization is necessary.
inline Result<training_checkpoint::RestoredAccumulatedAdamWGroup> create_named_adamw_training(
    std::vector<checkpoint::NamedTensor> parameters,
    std::span<const training_checkpoint::AdamWGroupEntryConfig> configs,OptimizerSchedule schedule) {
    return detail::create_named_training_state<training_checkpoint::RestoredAccumulatedAdamWGroup,
        training_checkpoint::AdamWGroupEntryConfig,AdamW,ScheduledAdamWGroup>(
        std::move(parameters),configs,std::move(schedule),[](TensorView p,const auto& c){
            return AdamW::create(p,c.learning_rate,c.beta1,c.beta2,c.epsilon,c.weight_decay);
        });
}
inline Result<training_checkpoint::RestoredAccumulatedMomentumGroup> create_named_momentum_training(
    std::vector<checkpoint::NamedTensor> parameters,
    std::span<const training_checkpoint::MomentumGroupEntryConfig> configs,OptimizerSchedule schedule) {
    return detail::create_named_training_state<training_checkpoint::RestoredAccumulatedMomentumGroup,
        training_checkpoint::MomentumGroupEntryConfig,MomentumSGD,ScheduledMomentumSGDGroup>(
        std::move(parameters),configs,std::move(schedule),[](TensorView p,const auto& c){
            return MomentumSGD::create(p,c.learning_rate,c.momentum,c.weight_decay);
        });
}
inline Result<training_checkpoint::RestoredAccumulatedRMSPropGroup> create_named_rmsprop_training(
    std::vector<checkpoint::NamedTensor> parameters,
    std::span<const training_checkpoint::RMSPropGroupEntryConfig> configs,OptimizerSchedule schedule) {
    return detail::create_named_training_state<training_checkpoint::RestoredAccumulatedRMSPropGroup,
        training_checkpoint::RMSPropGroupEntryConfig,RMSProp,ScheduledRMSPropGroup>(
        std::move(parameters),configs,std::move(schedule),[](TensorView p,const auto& c){
            return RMSProp::create(p,c.learning_rate,c.decay,c.epsilon,c.weight_decay);
        });
}

namespace detail {
struct BoundNamedGraph { std::vector<NodeId> targets;std::vector<InputBinding> bindings; };
template<NamedAccumulatedTrainingState State>
Result<BoundNamedGraph> bind_named_graph(const State& state,const Graph& graph,
    std::span<const NamedParameterNode> nodes,std::span<const InputBinding> inputs,
    std::stop_token stop) {
    try {
        if(stop.stop_requested())return std::unexpected(Error{ErrorCode::cancelled,"Named graph accumulation cancelled"});
        if(state.parameters.empty() || nodes.size()!=state.parameters.size() ||
            nodes.size()!=state.optimizer.optimizers().size())
            return std::unexpected(Error{ErrorCode::invalid_shape,"Named graph parameter count differs"});
        std::vector<NodeId> targets;targets.reserve(nodes.size());
        std::vector<InputBinding> bound;bound.reserve(nodes.size());
        for(const auto& parameter:state.parameters) {
            const auto matches=[&](const auto& x){ return x.name==parameter.name; };
            auto n=std::find_if(nodes.begin(),nodes.end(),matches);
            if(parameter.name.empty() || n==nodes.end() || std::count_if(nodes.begin(),nodes.end(),matches)!=1 ||
                n->node>=graph.nodes().size() || std::find(targets.begin(),targets.end(),n->node)!=targets.end())
                return std::unexpected(Error{ErrorCode::invalid_data,"Named graph parameter name or node differs"});
            const auto& candidate=graph.nodes()[n->node];
            if(candidate.op!=GraphOp::input || candidate.dtype!=DType::f32 || parameter.tensor.dtype()!=DType::f32 ||
                candidate.shape!=parameter.tensor.shape())
                return std::unexpected(Error{ErrorCode::invalid_shape,"Named graph parameter must bind a matching F32 input"});
            if(std::find_if(inputs.begin(),inputs.end(),[&](const auto& input){return input.node==n->node;})!=inputs.end())
                return std::unexpected(Error{ErrorCode::invalid_data,"External graph input overrides a named parameter"});
            targets.push_back(n->node);bound.push_back({n->node,parameter.tensor.view()});
        }
        bound.insert(bound.end(),inputs.begin(),inputs.end());
        return BoundNamedGraph{std::move(targets),std::move(bound)};
    } catch(const std::bad_alloc&) {
        return std::unexpected(Error{ErrorCode::allocation,"Named graph accumulation allocation failed"});
    } catch(const std::length_error&) {
        return std::unexpected(Error{ErrorCode::allocation,"Named graph accumulation size exceeds limits"});
    }
}

template<NamedAccumulatedTrainingState State>
Result<void> accumulate_named_graph_impl(State& state,const Graph& graph,
    std::span<const NamedParameterNode> nodes,std::span<const InputBinding> inputs,
    NodeId output,std::optional<TensorView> seed,std::size_t weight,std::stop_token stop) {
    auto bound=bind_named_graph(state,graph,nodes,inputs,stop);
    if(!bound)return std::unexpected(bound.error());
    if(seed)return state.accumulator.accumulate_graph_seeded(graph,bound->bindings,output,*seed,bound->targets,weight,stop);
    return state.accumulator.accumulate_graph(graph,bound->bindings,output,bound->targets,weight,stop);
}
} // namespace detail

template<NamedAccumulatedTrainingState State>
Result<void> accumulate_named_graph(State& state,const Graph& graph,
    std::span<const NamedParameterNode> nodes,std::span<const InputBinding> inputs,
    NodeId loss,std::size_t weight,std::stop_token stop={}) {
    return detail::accumulate_named_graph_impl(state,graph,nodes,inputs,loss,std::nullopt,weight,stop);
}

// Explicit incoming VJP seed. The existing native differentiate_seeded
// requires the exact output shape and F32 dtype; never silently reduce it.
template<NamedAccumulatedTrainingState State>
Result<void> accumulate_named_graph_seeded(State& state,const Graph& graph,
    std::span<const NamedParameterNode> nodes,std::span<const InputBinding> inputs,
    NodeId output,TensorView seed,std::size_t weight,std::stop_token stop={}) {
    return detail::accumulate_named_graph_impl(state,graph,nodes,inputs,output,seed,weight,stop);
}

// Forward only with current parameter owners. No optimizer or pending
// gradient mutation; training-mode behavior remains explicit in GraphParameters.
template<NamedAccumulatedTrainingState State>
Result<std::vector<Tensor>> evaluate_named_graph(const State& state,const Graph& graph,
    std::span<const NamedParameterNode> nodes,std::span<const InputBinding> inputs,
    std::span<const NodeId> outputs,std::stop_token stop={}) {
    auto bound=detail::bind_named_graph(state,graph,nodes,inputs,stop);
    if(!bound)return std::unexpected(bound.error());
    return graph.execute(bound->bindings,outputs,stop);
}

// Ingest an explicitly unscaled external mean-gradient microbatch by name.
// The caller attests the completed step of the parameter snapshot used to
// compute the gradients. Stale-step data is rejected rather than applied to
// the next model state. This is not a remote/distributed synchronization API.
template<NamedAccumulatedTrainingState State>
Result<void> accumulate_named_gradients(State& state,
    std::span<const checkpoint::NamedTensorView> gradients,std::size_t weight,
    std::size_t parameter_step,std::stop_token stop={}) {
    try {
        if(stop.stop_requested())return std::unexpected(Error{ErrorCode::cancelled,"Named external gradient accumulation cancelled"});
        if(parameter_step!=state.optimizer.step_count())
            return std::unexpected(Error{ErrorCode::invalid_data,"Named gradients belong to a different parameter step"});
        if(state.parameters.empty() || gradients.size()!=state.parameters.size() ||
            state.parameters.size()!=state.optimizer.optimizers().size())
            return std::unexpected(Error{ErrorCode::invalid_shape,"Named external gradient count differs"});
        std::vector<TensorView> ordered;ordered.reserve(gradients.size());
        std::vector<bool> used(gradients.size(),false);
        for(const auto& p:state.parameters) {
            const auto matching=[&](const auto& g){return g.name==p.name;};
            const auto found=std::find_if(gradients.begin(),gradients.end(),matching);
            if(p.name.empty() || found==gradients.end() ||
                std::count_if(gradients.begin(),gradients.end(),matching)!=1)
                return std::unexpected(Error{ErrorCode::invalid_data,"Named external gradient names differ"});
            const auto i=static_cast<std::size_t>(found-gradients.begin());
            if(used[i])return std::unexpected(Error{ErrorCode::invalid_data,"Named external gradient names repeat"});
            if(p.tensor.dtype()!=DType::f32 || found->tensor.dtype()!=DType::f32 ||
                p.tensor.shape()!=found->tensor.shape())
                return std::unexpected(Error{ErrorCode::invalid_shape,"Named external gradient must match F32 parameter shape"});
            used[i]=true;ordered.push_back(found->tensor);
        }
        return state.accumulator.accumulate(ordered,weight,stop);
    } catch(const std::bad_alloc&) {
        return std::unexpected(Error{ErrorCode::allocation,"Named external gradient allocation failed"});
    } catch(const std::length_error&) {
        return std::unexpected(Error{ErrorCode::allocation,"Named external gradient size exceeds limits"});
    }
}

// Combine two local pending partitions only when their named owned
// parameter snapshots (including completed-step and exact value bytes) agree.
// Source stays unchanged. Caller controls partition duplication.
template<NamedAccumulatedTrainingState Target,NamedAccumulatedTrainingState Source>
Result<void> merge_named_pending_gradients(Target& target,const Source& source,std::stop_token stop={}) {
    try {
        if(stop.stop_requested())return std::unexpected(Error{ErrorCode::cancelled,"Named pending gradient merge cancelled"});
        if(static_cast<const void*>(&target)==static_cast<const void*>(&source))
            return std::unexpected(Error{ErrorCode::invalid_data,"Cannot merge trainer into itself"});
        if(target.optimizer.step_count()!=source.optimizer.step_count() ||
            target.parameters.empty() || target.parameters.size()!=source.parameters.size() ||
            target.parameters.size()!=target.optimizer.optimizers().size() ||
            source.parameters.size()!=source.optimizer.optimizers().size())
            return std::unexpected(Error{ErrorCode::invalid_data,"Named pending gradient model step or count differs"});
        auto sums=source.accumulator.weighted_sums();if(!sums)return std::unexpected(sums.error());
        if(source.accumulator.microbatches() && sums->size()!=source.parameters.size())
            return std::unexpected(Error{ErrorCode::invalid_shape,"Named pending gradient member count differs"});
        std::vector<TensorView> ordered;ordered.reserve(sums->size());
        std::vector<bool> used(source.parameters.size(),false);
        for(const auto& p:target.parameters) {
            if(stop.stop_requested())return std::unexpected(Error{ErrorCode::cancelled,"Named pending gradient merge cancelled"});
            const auto matching=[&](const auto& q){return p.name==q.name;};
            const auto found=std::find_if(source.parameters.begin(),source.parameters.end(),matching);
            if(p.name.empty() || found==source.parameters.end() ||
                std::count_if(source.parameters.begin(),source.parameters.end(),matching)!=1)
                return std::unexpected(Error{ErrorCode::invalid_data,"Named pending gradient parameter names differ"});
            const auto i=static_cast<std::size_t>(found-source.parameters.begin());
            const TensorView a=p.tensor.view(),b=found->tensor.view();
            if(used[i] || a.dtype()!=DType::f32 || b.dtype()!=DType::f32 || a.shape()!=b.shape() ||
                !std::equal(a.storage.begin(),a.storage.end(),b.storage.begin(),b.storage.end()))
                return std::unexpected(Error{ErrorCode::invalid_data,"Named pending gradient parameter values differ"});
            used[i]=true;
            if(!sums->empty()) {
                if((*sums)[i].shape()!=a.shape())
                    return std::unexpected(Error{ErrorCode::invalid_shape,"Named pending gradient shape differs"});
                ordered.push_back((*sums)[i].view());
            }
        }
        auto reordered=WeightedGradientAccumulator::from_sums(ordered,source.accumulator.microbatches(),
            source.accumulator.total_weight());
        if(!reordered)return std::unexpected(reordered.error());
        return target.accumulator.merge(*reordered,stop);
    } catch(const std::bad_alloc&) {
        return std::unexpected(Error{ErrorCode::allocation,"Named pending gradient merge allocation failed"});
    } catch(const std::length_error&) {
        return std::unexpected(Error{ErrorCode::allocation,"Named pending gradient merge size exceeds limits"});
    }
}

// Owning diagnostic snapshot of current parameters and optional pending
// mean gradients. This is not the lossless optimizer-resume representation.
struct NamedTrainingSnapshot {
    std::size_t completed_steps,microbatches,total_weight;
    float next_learning_rate;
    std::vector<checkpoint::NamedTensor> parameters,pending_mean_gradients;
};
template<NamedAccumulatedTrainingState State>
Result<NamedTrainingSnapshot> inspect_named_training(const State& state) {
    try {
        if(state.parameters.empty() || state.parameters.size()!=state.optimizer.optimizers().size())
            return std::unexpected(Error{ErrorCode::invalid_shape,"Named training snapshot parameter count differs"});
        NamedTrainingSnapshot result{state.optimizer.step_count(),state.accumulator.microbatches(),
            state.accumulator.total_weight(),state.optimizer.next_learning_rate(),{},{}};
        result.parameters.reserve(state.parameters.size());
        for(const auto& p:state.parameters) {
            auto owned=p.tensor.clone();if(!owned)return std::unexpected(owned.error());
            result.parameters.emplace_back(p.name,std::move(*owned));
        }
        if(result.microbatches) {
            auto means=state.accumulator.mean();if(!means)return std::unexpected(means.error());
            if(means->size()!=state.parameters.size())
                return std::unexpected(Error{ErrorCode::invalid_shape,"Named training snapshot gradient count differs"});
            result.pending_mean_gradients.reserve(means->size());
            for(std::size_t i=0;i<means->size();++i) {
                if((*means)[i].shape()!=state.parameters[i].tensor.shape())
                    return std::unexpected(Error{ErrorCode::invalid_shape,"Named training snapshot gradient shape differs"});
                result.pending_mean_gradients.emplace_back(state.parameters[i].name,std::move((*means)[i]));
            }
        }
        return result;
    } catch(const std::bad_alloc&) {
        return std::unexpected(Error{ErrorCode::allocation,"Named training snapshot allocation failed"});
    } catch(const std::length_error&) {
        return std::unexpected(Error{ErrorCode::allocation,"Named training snapshot size exceeds limits"});
    }
}

// Durable in-memory GGUF from the current owning state, including exact
// pending F64 sums and correct optimizer moments, without caller-built views.
template<NamedAccumulatedTrainingState State>
checkpoint::Result<cx::Buffer> checkpoint_named_training(const State& state,GgufWriteOptions options={}) {
    try {
        std::vector<checkpoint::NamedTensorView> parameters;parameters.reserve(state.parameters.size());
        for(const auto& p:state.parameters)parameters.push_back({p.name,p.tensor.view()});
        if constexpr(std::is_same_v<State,training_checkpoint::RestoredAccumulatedAdamWGroup>)
            return training_checkpoint::save_accumulated_adamw_group(state.optimizer,parameters,state.accumulator,std::move(options));
        else if constexpr(std::is_same_v<State,training_checkpoint::RestoredAccumulatedMomentumGroup>)
            return training_checkpoint::save_accumulated_momentum_group(state.optimizer,parameters,state.accumulator,std::move(options));
        else
            return training_checkpoint::save_accumulated_rmsprop_group(state.optimizer,parameters,state.accumulator,std::move(options));
    } catch(const std::bad_alloc&) {
        return std::unexpected(checkpoint::Error{checkpoint::Error::Code::limit_exceeded,"Named training checkpoint allocation failed"});
    } catch(const std::length_error&) {
        return std::unexpected(checkpoint::Error{checkpoint::Error::Code::limit_exceeded,"Named training checkpoint size exceeds limits"});
    }
}

// Commit a weighted update into the named state owners only on success. A
// returned receipt contains counters, not copies of the updated parameters.
template<NamedAccumulatedTrainingState State>
Result<NamedTrainingReceipt> apply_named_accumulated_gradients(State& state,
    std::optional<double> max_norm={},std::stop_token stop={}) {
    try {
        std::vector<TensorView> parameters;parameters.reserve(state.parameters.size());
        for(const auto& p:state.parameters)parameters.push_back(p.tensor.view());
        auto updated=apply_accumulated_gradients(state.optimizer,state.accumulator,parameters,max_norm,stop);
        if(!updated)return std::unexpected(updated.error());
        for(std::size_t i=0;i<state.parameters.size();++i)
            state.parameters[i].tensor=std::move(updated->parameters[i]);
        return NamedTrainingReceipt{updated->completed_steps,updated->microbatches,updated->total_weight,
            updated->learning_rate,updated->pre_clip_norm,updated->clip_scale};
    } catch(const std::bad_alloc&) {
        return std::unexpected(Error{ErrorCode::allocation,"Named graph optimizer allocation failed"});
    } catch(const std::length_error&) {
        return std::unexpected(Error{ErrorCode::allocation,"Named graph optimizer size exceeds limits"});
    }
}

// One borrowed microbatch in an effective-batch training update. Explicit
// seed supports non-scalar reverse mode; missing seed requires scalar loss.
struct NamedGraphMicrobatch {
    std::span<const InputBinding> inputs;
    NodeId output;
    std::size_t weight;
    std::optional<TensorView> seed{};
};

// Treat the specified set of microbatches and existing pending gradients
// as one transaction: no new pending gradients or parameter/moment changes
// survive a failed microbatch, cancellation, or failed optimizer commit.
template<NamedAccumulatedTrainingState State>
Result<NamedTrainingReceipt> run_named_training_step(State& state,const Graph& graph,
    std::span<const NamedParameterNode> nodes,std::span<const NamedGraphMicrobatch> batches,
    std::optional<double> max_norm={},std::stop_token stop={}) {
    try {
        if(stop.stop_requested())return std::unexpected(Error{ErrorCode::cancelled,"Named training step cancelled"});
        if(batches.empty())return std::unexpected(Error{ErrorCode::invalid_data,"Named training step requires a microbatch"});
        WeightedGradientAccumulator staged;
        auto existing=staged.merge(state.accumulator,stop);
        if(!existing)return std::unexpected(existing.error());
        for(const auto& batch:batches) {
            auto bound=detail::bind_named_graph(state,graph,nodes,batch.inputs,stop);
            if(!bound)return std::unexpected(bound.error());
            auto added=batch.seed?
                staged.accumulate_graph_seeded(graph,bound->bindings,batch.output,*batch.seed,bound->targets,batch.weight,stop):
                staged.accumulate_graph(graph,bound->bindings,batch.output,bound->targets,batch.weight,stop);
            if(!added)return std::unexpected(added.error());
        }
        std::vector<TensorView> parameters;parameters.reserve(state.parameters.size());
        for(const auto& p:state.parameters)parameters.push_back(p.tensor.view());
        auto updated=apply_accumulated_gradients(state.optimizer,staged,parameters,max_norm,stop);
        if(!updated)return std::unexpected(updated.error());
        // Optimizer committed successfully; these remaining owner moves and
        // pending-state clear cannot fail.
        for(std::size_t i=0;i<state.parameters.size();++i)
            state.parameters[i].tensor=std::move(updated->parameters[i]);
        state.accumulator.clear();
        return NamedTrainingReceipt{updated->completed_steps,updated->microbatches,updated->total_weight,
            updated->learning_rate,updated->pre_clip_norm,updated->clip_scale};
    } catch(const std::bad_alloc&) {
        return std::unexpected(Error{ErrorCode::allocation,"Named training step allocation failed"});
    } catch(const std::length_error&) {
        return std::unexpected(Error{ErrorCode::allocation,"Named training step size exceeds limits"});
    }
}

// Read the true denominator of a masked sequence loss using its owned
// constant mask and labels, as produced by Graph::training_batch_cross_entropy.
// Dynamic mask inputs are intentionally excluded from this helper.
inline Result<std::size_t> named_sequence_supervised_count(const Graph& graph,NodeId loss) {
    try {
        const auto nodes=graph.nodes();
        if(loss>=nodes.size() || nodes[loss].op!=GraphOp::masked_sequence_cross_entropy ||
            nodes[loss].inputs.size()!=2)
            return std::unexpected(Error{ErrorCode::graph,"Expected masked sequence cross entropy node"});
        const auto& node=nodes[loss];
        if(node.inputs[0]>=nodes.size() || node.inputs[1]>=nodes.size())
            return std::unexpected(Error{ErrorCode::graph,"Invalid masked sequence operands"});
        const auto& logits=nodes[node.inputs[0]];const auto& mask=nodes[node.inputs[1]];
        if(logits.shape.size()!=3 || mask.op!=GraphOp::constant || !mask.constant)
            return std::unexpected(Error{ErrorCode::invalid_data,"Sequence weight requires owned constant supervision mask"});
        auto values=sequence_mask_values(mask.constant->view(),Shape{logits.shape[0],logits.shape[1]});
        if(!values)return std::unexpected(values.error());
        if(values->size()!=node.parameters.sequence_labels.size())
            return std::unexpected(Error{ErrorCode::invalid_shape,"Sequence supervision labels differ"});
        std::size_t count=0;
        for(std::size_t i=0;i<values->size();++i) {
            const auto label=node.parameters.sequence_labels[i];
            if((*values)[i] && (!node.parameters.ignored_class_id || label!=*node.parameters.ignored_class_id)) {
                if(label>=logits.shape[2])
                    return std::unexpected(Error{ErrorCode::index,"Sequence supervision label outside classes"});
                ++count;
            }
        }
        return count;
    } catch(const std::bad_alloc&) {
        return std::unexpected(Error{ErrorCode::allocation,"Sequence weight allocation failed"});
    } catch(const std::length_error&) {
        return std::unexpected(Error{ErrorCode::allocation,"Sequence weight size exceeds limits"});
    }
}

template<NamedAccumulatedTrainingState State>
Result<void> accumulate_named_sequence_graph(State& state,const Graph& graph,
    std::span<const NamedParameterNode> nodes,std::span<const InputBinding> inputs,
    NodeId loss,std::stop_token stop={}) {
    if(stop.stop_requested())return std::unexpected(Error{ErrorCode::cancelled,"Sequence training cancelled"});
    auto count=named_sequence_supervised_count(graph,loss);
    if(!count)return std::unexpected(count.error());
    if(!*count)return std::unexpected(Error{ErrorCode::invalid_data,"Sequence microbatch has no supervised positions"});
    return accumulate_named_graph(state,graph,nodes,inputs,loss,*count,stop);
}

// Each ragged microbatch may have a genuinely different graph shape/labels.
// A step commits exactly the total number of supervised positions across them.
struct NamedSequenceMicrobatch {
    const Graph& graph;
    std::span<const NamedParameterNode> nodes;
    std::span<const InputBinding> inputs;
    NodeId loss;
};
template<NamedAccumulatedTrainingState State>
Result<NamedTrainingReceipt> run_named_sequence_training_step(State& state,
    std::span<const NamedSequenceMicrobatch> batches,std::optional<double> max_norm={},std::stop_token stop={}) {
    try {
        if(stop.stop_requested())return std::unexpected(Error{ErrorCode::cancelled,"Sequence training cancelled"});
        if(batches.empty())return std::unexpected(Error{ErrorCode::invalid_data,"Sequence training requires a microbatch"});
        WeightedGradientAccumulator staged;
        auto existing=staged.merge(state.accumulator,stop);if(!existing)return std::unexpected(existing.error());
        for(const auto& batch:batches) {
            auto count=named_sequence_supervised_count(batch.graph,batch.loss);
            if(!count)return std::unexpected(count.error());
            if(!*count)return std::unexpected(Error{ErrorCode::invalid_data,"Sequence microbatch has no supervised positions"});
            auto bound=detail::bind_named_graph(state,batch.graph,batch.nodes,batch.inputs,stop);
            if(!bound)return std::unexpected(bound.error());
            auto added=staged.accumulate_graph(batch.graph,bound->bindings,batch.loss,bound->targets,*count,stop);
            if(!added)return std::unexpected(added.error());
        }
        std::vector<TensorView> parameters;parameters.reserve(state.parameters.size());
        for(const auto& p:state.parameters)parameters.push_back(p.tensor.view());
        auto updated=apply_accumulated_gradients(state.optimizer,staged,parameters,max_norm,stop);
        if(!updated)return std::unexpected(updated.error());
        for(std::size_t i=0;i<state.parameters.size();++i)state.parameters[i].tensor=std::move(updated->parameters[i]);
        state.accumulator.clear();
        return NamedTrainingReceipt{updated->completed_steps,updated->microbatches,updated->total_weight,
            updated->learning_rate,updated->pre_clip_norm,updated->clip_scale};
    } catch(const std::bad_alloc&) {
        return std::unexpected(Error{ErrorCode::allocation,"Sequence training allocation failed"});
    } catch(const std::length_error&) {
        return std::unexpected(Error{ErrorCode::allocation,"Sequence training size exceeds limits"});
    }
}

struct NamedSequenceEvaluation {
    struct Microbatch { std::size_t supervised_positions;float mean_nll; };
    std::vector<Microbatch> batches;
    std::size_t supervised_positions=0;
    double total_nll=0.0,mean_nll=0.0;
    // exp(mean_nll), undefined when the exponential cannot be represented.
    // Interpretable as language-model perplexity only for that task.
    std::optional<double> exp_mean_nll;
};

// Evaluate independently shaped token-loss graphs without mutating pending
// training state. Compute a token-weighted mean of native per-batch means.
template<NamedAccumulatedTrainingState State>
Result<NamedSequenceEvaluation> evaluate_named_sequence_batches(const State& state,
    std::span<const NamedSequenceMicrobatch> batches,std::stop_token stop={}) {
    try {
        if(stop.stop_requested())return std::unexpected(Error{ErrorCode::cancelled,"Sequence evaluation cancelled"});
        if(batches.empty())return std::unexpected(Error{ErrorCode::invalid_data,"Sequence evaluation requires a microbatch"});
        NamedSequenceEvaluation report;report.batches.reserve(batches.size());
        for(const auto& batch:batches) {
            if(stop.stop_requested())return std::unexpected(Error{ErrorCode::cancelled,"Sequence evaluation cancelled"});
            auto count=named_sequence_supervised_count(batch.graph,batch.loss);
            if(!count)return std::unexpected(count.error());
            if(!*count)return std::unexpected(Error{ErrorCode::invalid_data,"Sequence evaluation microbatch has no supervised positions"});
            if(*count>std::numeric_limits<std::size_t>::max()-report.supervised_positions)
                return std::unexpected(Error{ErrorCode::overflow,"Sequence evaluation token count overflow"});
            auto result=evaluate_named_graph(state,batch.graph,batch.nodes,batch.inputs,std::array{batch.loss},stop);
            if(!result)return std::unexpected(result.error());
            if(result->size()!=1 || !(*result)[0].shape().empty())
                return std::unexpected(Error{ErrorCode::invalid_shape,"Sequence evaluation requires scalar mean loss"});
            auto mean=read_f32((*result)[0].view(),{});
            if(!mean)return std::unexpected(mean.error());
            if(!std::isfinite(*mean))return std::unexpected(Error{ErrorCode::invalid_data,"Sequence evaluation loss is nonfinite"});
            report.batches.push_back({*count,*mean});
            report.supervised_positions+=*count;
            report.total_nll+=static_cast<double>(*mean)*static_cast<double>(*count);
            if(!std::isfinite(report.total_nll))return std::unexpected(Error{ErrorCode::overflow,"Sequence evaluation total loss overflow"});
        }
        if(stop.stop_requested())return std::unexpected(Error{ErrorCode::cancelled,"Sequence evaluation cancelled"});
        report.mean_nll=report.total_nll/static_cast<double>(report.supervised_positions);
        const double exponential=std::exp(report.mean_nll);
        if(std::isfinite(exponential))report.exp_mean_nll=exponential;
        return report;
    } catch(const std::bad_alloc&) {
        return std::unexpected(Error{ErrorCode::allocation,"Sequence evaluation allocation failed"});
    } catch(const std::length_error&) {
        return std::unexpected(Error{ErrorCode::allocation,"Sequence evaluation size exceeds limits"});
    }
}

struct NamedSequenceEpochReport {
    std::size_t input_microbatches;
    // First uncommitted index into the supplied span; retry from this offset.
    std::size_t next_microbatch=0;
    std::vector<NamedTrainingReceipt> updates;
    std::optional<Error> stopped;
    bool complete() const noexcept { return !stopped && next_microbatch==input_microbatches; }
};

// Synchronous training loop over caller-owned sequence graphs. Each effective
// update is independently transactional; earlier committed updates survive a
// later failed batch. The short final window commits instead of dropping data.
template<NamedAccumulatedTrainingState State>
Result<NamedSequenceEpochReport> run_named_sequence_epoch(State& state,
    std::span<const NamedSequenceMicrobatch> batches,std::size_t microbatches_per_update,
    std::optional<double> max_norm={},std::stop_token stop={}) {
    if(!microbatches_per_update)
        return std::unexpected(Error{ErrorCode::invalid_data,"Sequence epoch requires positive microbatch window"});
    try {
        NamedSequenceEpochReport report{batches.size()};
        if(batches.empty())return report;
        const auto windows=batches.size()/microbatches_per_update+
            (batches.size()%microbatches_per_update!=0);
        // Preallocate receipts before any irreversible optimizer update.
        report.updates.reserve(windows);
        while(report.next_microbatch<batches.size()) {
            const auto count=std::min(microbatches_per_update,batches.size()-report.next_microbatch);
            auto result=run_named_sequence_training_step(state,batches.subspan(report.next_microbatch,count),max_norm,stop);
            if(!result) {
                report.stopped.emplace(std::move(result.error()));
                return report;
            }
            report.updates.push_back(std::move(*result));report.next_microbatch+=count;
        }
        return report;
    } catch(const std::bad_alloc&) {
        return std::unexpected(Error{ErrorCode::allocation,"Sequence epoch allocation failed"});
    } catch(const std::length_error&) {
        return std::unexpected(Error{ErrorCode::allocation,"Sequence epoch receipt count exceeds limits"});
    }
}

} // namespace cx::tensor
