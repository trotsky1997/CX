#include <cx/tensor/training_checkpoint.hpp>

#include <array>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include <charconv>
#include <map>
#include <cmath>
#include <new>
#include <stdexcept>

namespace cx::tensor::training_checkpoint {
namespace {

constexpr std::string_view parameters_prefix = "parameters/";
constexpr std::string_view gradients_prefix = "gradients/";
constexpr std::string_view first_moments_prefix = "first_moments/";
constexpr std::string_view second_moments_prefix = "second_moments/";

void append_views(std::vector<checkpoint::NamedTensorView>& output,
                  std::string_view prefix,
                  std::span<const checkpoint::NamedTensorView> input) {
    for (const auto& entry : input) {
        std::string name;
        name.reserve(prefix.size() + entry.name.size());
        name.append(prefix);
        name.append(entry.name);
        output.push_back({std::move(name), entry.tensor});
    }
}

void extract_group(std::vector<checkpoint::NamedTensor>& tensors,
                   std::string_view prefix,
                   std::vector<checkpoint::NamedTensor>& destination) {
    for (auto& entry : tensors) {
        if (entry.name.starts_with(prefix)) {
            entry.name.erase(0, prefix.size());
            destination.emplace_back(std::move(entry.name), std::move(entry.tensor));
        }
    }
}

} // namespace

checkpoint::Result<cx::Buffer> save(const TrainingCheckpointView& training,
                                    GgufWriteOptions options) {
    std::vector<checkpoint::NamedTensorView> tensors;
    tensors.reserve(training.parameters.size() + training.gradients.size() +
                    training.first_moments.size() + training.second_moments.size());
    append_views(tensors, parameters_prefix, training.parameters);
    append_views(tensors, gradients_prefix, training.gradients);
    append_views(tensors, first_moments_prefix, training.first_moments);
    append_views(tensors, second_moments_prefix, training.second_moments);
    return checkpoint::save(training.step, tensors, std::move(options));
}

checkpoint::Result<TrainingCheckpoint> load(cx::Bytes image,
                                            checkpoint::LoadLimits limits,
                                            gguf::Limits gguf_limits) {
    auto loaded = checkpoint::load(image, limits, gguf_limits);
    if (!loaded) {
        return std::unexpected(std::move(loaded.error()));
    }

    TrainingCheckpoint result;
    result.step = std::move(loaded->step);
    extract_group(loaded->tensors, parameters_prefix, result.parameters);
    extract_group(loaded->tensors, gradients_prefix, result.gradients);
    extract_group(loaded->tensors, first_moments_prefix, result.first_moments);
    extract_group(loaded->tensors, second_moments_prefix, result.second_moments);
    return result;
}

namespace {
using Code = checkpoint::Error::Code;
auto failed(Code code, std::string message) {
    return std::unexpected(checkpoint::Error{code,std::move(message)});
}
template<class Entries>
auto names(const Entries& entries) {
    std::map<std::string_view,std::size_t> index;
    for (std::size_t i=0;i<entries.size();++i)
        if (entries[i].name.empty() || !index.emplace(entries[i].name,i).second)
            return std::map<std::string_view,std::size_t>{};
    return index;
}
bool finite_f32(TensorView view, const Shape& shape) {
    if (view.dtype()!=DType::f32 || view.shape()!=shape) return false;
    auto bytes=required_bytes(view.layout);
    auto count=elements(shape);
    if (!bytes || *bytes>view.storage.size() || !count) return false;
    for (std::size_t i=0;i<*count;++i) {
        auto value=read_f32(view,index_from_linear(shape,i));
        if (!value || !std::isfinite(*value)) return false;
    }
    return true;
}
template<class F> auto guarded_checkpoint(F&& action) -> decltype(action()) {
    try { return action(); }
    catch (const std::bad_alloc&) { return failed(Code::limit_exceeded,"Optimizer group checkpoint allocation failed"); }
    catch (const std::length_error&) { return failed(Code::limit_exceeded,"Optimizer group checkpoint size exceeds limits"); }
}
}

checkpoint::Result<cx::Buffer> save_adamw_group(const ScheduledAdamWGroup& group,
    std::span<const checkpoint::NamedTensorView> parameters,
    std::span<const checkpoint::NamedTensorView> gradients, GgufWriteOptions options) {
    return guarded_checkpoint([&]() -> checkpoint::Result<cx::Buffer> {
        const auto states=group.optimizers();
        if (states.empty() || parameters.size()!=states.size() ||
            (!gradients.empty() && gradients.size()!=states.size()))
            return failed(Code::invalid_argument,"AdamW group checkpoint parameter or gradient count differs");
        auto pn=names(parameters),gn=names(gradients);
        if (pn.size()!=parameters.size() || gn.size()!=gradients.size())
            return failed(Code::duplicate_name,"AdamW group checkpoint names must be nonempty and unique");
        std::vector<checkpoint::NamedTensorView> first,second;
        first.reserve(states.size());second.reserve(states.size());
        for (std::size_t i=0;i<states.size();++i) {
            const auto& parameter=parameters[i];
            const auto m=states[i].first_moment(),v=states[i].second_moment();
            if (!finite_f32(parameter.tensor,m.shape()) || !finite_f32(m,m.shape()) || !finite_f32(v,m.shape()))
                return failed(Code::invalid_argument,"AdamW group checkpoint tensors must be finite F32 with matching shapes");
            if (!gradients.empty()) {
                const auto g=gn.find(parameter.name);
                if (g==gn.end() || !finite_f32(gradients[g->second].tensor,m.shape()))
                    return failed(Code::invalid_argument,"AdamW group checkpoint gradient names or shapes differ");
            }
            first.push_back({parameter.name,m});second.push_back({parameter.name,v});
        }
        const auto step=std::to_string(group.step_count());
        return save({step,parameters,gradients,first,second},std::move(options));
    });
}

namespace {
checkpoint::Result<RestoredAdamWGroup> restore_adamw_maps(TrainingCheckpoint saved,
    std::span<const AdamWGroupEntryConfig> configs,OptimizerSchedule schedule) {
    return guarded_checkpoint([&]() -> checkpoint::Result<RestoredAdamWGroup> {
        if (configs.empty() || names(configs).size()!=configs.size())
            return failed(Code::invalid_argument,"AdamW group configs require nonempty unique names");
        std::size_t step=0;
        auto parsed=std::from_chars(saved.step.data(),saved.step.data()+saved.step.size(),step);
        if (parsed.ec!=std::errc{} || parsed.ptr!=saved.step.data()+saved.step.size())
            return failed(Code::invalid_format,"AdamW group checkpoint step is not an unsigned integer");
        const auto pn=names(saved.parameters),mn=names(saved.first_moments),vn=names(saved.second_moments),gn=names(saved.gradients);
        const auto n=configs.size();
        if (pn.size()!=n || mn.size()!=n || vn.size()!=n ||
            saved.parameters.size()!=n || saved.first_moments.size()!=n || saved.second_moments.size()!=n ||
            (!saved.gradients.empty() && (gn.size()!=n || saved.gradients.size()!=n)))
            return failed(Code::invalid_format,"AdamW group checkpoint named maps differ");
        std::vector<AdamW> states;
        std::vector<checkpoint::NamedTensor> parameters,gradients;
        states.reserve(n);parameters.reserve(n);gradients.reserve(saved.gradients.size());
        // Validate all names before moving entries; the string_views in the
        // maps borrow their existing names until restoration completes.
        std::vector<std::array<std::size_t,4>> indices;indices.reserve(n);
        for (const auto& config:configs) {
            const auto p=pn.find(config.name),m=mn.find(config.name),v=vn.find(config.name),g=gn.find(config.name);
            if (p==pn.end() || m==mn.end() || v==vn.end() || (!saved.gradients.empty() && g==gn.end()))
                return failed(Code::invalid_format,"AdamW group checkpoint named maps differ");
            indices.push_back({p->second,m->second,v->second,g==gn.end()?0:g->second});
        }
        for (std::size_t i=0;i<n;++i) {
            const auto& config=configs[i];const auto ix=indices[i];
            auto& param=saved.parameters[ix[0]];auto& m=saved.first_moments[ix[1]].tensor;auto& v=saved.second_moments[ix[2]].tensor;
            if (!finite_f32(param.tensor.view(),m.shape()) || v.shape()!=m.shape())
                return failed(Code::invalid_format,"AdamW group checkpoint tensors must be finite F32 with matching shapes");
            if (!saved.gradients.empty() && !finite_f32(saved.gradients[ix[3]].tensor.view(),m.shape()))
                return failed(Code::invalid_format,"AdamW group checkpoint gradient names or shapes differ");
            auto state=AdamW::from_state(std::move(m),std::move(v),step,config.learning_rate,
                config.beta1,config.beta2,config.epsilon,config.weight_decay);
            if (!state) return failed(Code::invalid_format,state.error().message);
            states.push_back(std::move(*state));parameters.push_back(std::move(param));
            if (!saved.gradients.empty()) gradients.push_back(std::move(saved.gradients[ix[3]]));
        }
        auto optimizer=ScheduledAdamWGroup::from_optimizers(std::move(states),std::move(schedule));
        if (!optimizer) return failed(Code::invalid_format,optimizer.error().message);
        return RestoredAdamWGroup{std::move(*optimizer),std::move(parameters),std::move(gradients)};
    });
}

} // namespace

checkpoint::Result<RestoredAdamWGroup> load_adamw_group(cx::Bytes image,
    std::span<const AdamWGroupEntryConfig> configs, OptimizerSchedule schedule,
    checkpoint::LoadLimits limits, gguf::Limits gguf_limits) {
    return guarded_checkpoint([&]() -> checkpoint::Result<RestoredAdamWGroup> {
        auto saved=training_checkpoint::load(image,limits,gguf_limits);
        if (!saved) return std::unexpected(saved.error());
        return restore_adamw_maps(std::move(*saved),configs,std::move(schedule));
    });
}

checkpoint::Result<cx::Buffer> save_momentum_group(const ScheduledMomentumSGDGroup& group,
    std::span<const checkpoint::NamedTensorView> parameters,
    std::span<const checkpoint::NamedTensorView> gradients, GgufWriteOptions options) {
    return guarded_checkpoint([&]() -> checkpoint::Result<cx::Buffer> {
        const auto states=group.optimizers();
        if (states.empty() || parameters.size()!=states.size() ||
            (!gradients.empty() && gradients.size()!=states.size()))
            return failed(Code::invalid_argument,"Momentum group checkpoint parameter or gradient count differs");
        const auto pn=names(parameters),gn=names(gradients);
        if (pn.size()!=parameters.size() || gn.size()!=gradients.size())
            return failed(Code::duplicate_name,"Momentum group checkpoint names must be nonempty and unique");
        std::vector<checkpoint::NamedTensorView> velocities;velocities.reserve(states.size());
        for (std::size_t i=0;i<states.size();++i) {
            const auto& parameter=parameters[i];const auto v=states[i].velocity();
            if (!finite_f32(parameter.tensor,v.shape()) || !finite_f32(v,v.shape()))
                return failed(Code::invalid_argument,"Momentum group checkpoint tensors must be finite F32 with matching shapes");
            if (!gradients.empty()) {
                const auto g=gn.find(parameter.name);
                if (g==gn.end() || !finite_f32(gradients[g->second].tensor,v.shape()))
                    return failed(Code::invalid_argument,"Momentum group checkpoint gradient names or shapes differ");
            }
            velocities.push_back({parameter.name,v});
        }
        const auto step=std::to_string(group.step_count());
        return save({step,parameters,gradients,velocities,{}},std::move(options));
    });
}

namespace {
checkpoint::Result<RestoredMomentumGroup> restore_momentum_maps(TrainingCheckpoint saved,
    std::span<const MomentumGroupEntryConfig> configs,OptimizerSchedule schedule) {
    return guarded_checkpoint([&]() -> checkpoint::Result<RestoredMomentumGroup> {
        if (configs.empty() || names(configs).size()!=configs.size())
            return failed(Code::invalid_argument,"Momentum group configs require nonempty unique names");
        std::size_t step=0;
        auto parsed=std::from_chars(saved.step.data(),saved.step.data()+saved.step.size(),step);
        if (parsed.ec!=std::errc{} || parsed.ptr!=saved.step.data()+saved.step.size())
            return failed(Code::invalid_format,"Momentum group checkpoint step is not an unsigned integer");
        const auto pn=names(saved.parameters),vn=names(saved.first_moments),gn=names(saved.gradients);
        const auto n=configs.size();
        if (pn.size()!=n || vn.size()!=n || saved.parameters.size()!=n ||
            saved.first_moments.size()!=n || !saved.second_moments.empty() ||
            (!saved.gradients.empty() && (gn.size()!=n || saved.gradients.size()!=n)))
            return failed(Code::invalid_format,"Momentum group checkpoint named maps differ");
        std::vector<std::array<std::size_t,3>> indices;indices.reserve(n);
        for (const auto& config:configs) {
            const auto p=pn.find(config.name),v=vn.find(config.name),g=gn.find(config.name);
            if (p==pn.end() || v==vn.end() || (!saved.gradients.empty() && g==gn.end()))
                return failed(Code::invalid_format,"Momentum group checkpoint named maps differ");
            indices.push_back({p->second,v->second,g==gn.end()?0:g->second});
        }
        std::vector<MomentumSGD> states;states.reserve(n);
        std::vector<checkpoint::NamedTensor> parameters,gradients;
        parameters.reserve(n);gradients.reserve(saved.gradients.size());
        for (std::size_t i=0;i<n;++i) {
            const auto& config=configs[i];const auto ix=indices[i];
            auto& param=saved.parameters[ix[0]];auto& v=saved.first_moments[ix[1]].tensor;
            if (!finite_f32(param.tensor.view(),v.shape()) ||
                (!saved.gradients.empty() && !finite_f32(saved.gradients[ix[2]].tensor.view(),v.shape())))
                return failed(Code::invalid_format,"Momentum group checkpoint tensors must be finite F32 with matching shapes");
            auto state=MomentumSGD::from_state(std::move(v),step,config.learning_rate,
                config.momentum,config.weight_decay);
            if (!state) return failed(Code::invalid_format,state.error().message);
            states.push_back(std::move(*state));parameters.push_back(std::move(param));
            if (!saved.gradients.empty()) gradients.push_back(std::move(saved.gradients[ix[2]]));
        }
        auto optimizer=ScheduledMomentumSGDGroup::from_optimizers(std::move(states),std::move(schedule));
        if (!optimizer) return failed(Code::invalid_format,optimizer.error().message);
        return RestoredMomentumGroup{std::move(*optimizer),std::move(parameters),std::move(gradients)};
    });
}

} // namespace

checkpoint::Result<RestoredMomentumGroup> load_momentum_group(cx::Bytes image,
    std::span<const MomentumGroupEntryConfig> configs, OptimizerSchedule schedule,
    checkpoint::LoadLimits limits, gguf::Limits gguf_limits) {
    return guarded_checkpoint([&]() -> checkpoint::Result<RestoredMomentumGroup> {
        auto saved=training_checkpoint::load(image,limits,gguf_limits);
        if (!saved) return std::unexpected(saved.error());
        return restore_momentum_maps(std::move(*saved),configs,std::move(schedule));
    });
}

checkpoint::Result<cx::Buffer> save_rmsprop_group(const ScheduledRMSPropGroup& group,
    std::span<const checkpoint::NamedTensorView> parameters,
    std::span<const checkpoint::NamedTensorView> gradients, GgufWriteOptions options) {
    return guarded_checkpoint([&]() -> checkpoint::Result<cx::Buffer> {
        const auto states=group.optimizers();
        if (states.empty() || parameters.size()!=states.size() ||
            (!gradients.empty() && gradients.size()!=states.size()))
            return failed(Code::invalid_argument,"RMSProp group checkpoint parameter or gradient count differs");
        const auto pn=names(parameters),gn=names(gradients);
        if (pn.size()!=parameters.size() || gn.size()!=gradients.size())
            return failed(Code::duplicate_name,"RMSProp group checkpoint names must be nonempty and unique");
        std::vector<checkpoint::NamedTensorView> mean_squares;mean_squares.reserve(states.size());
        for (std::size_t i=0;i<states.size();++i) {
            const auto& parameter=parameters[i];const auto v=states[i].mean_square();
            if (!finite_f32(parameter.tensor,v.shape()) || !finite_f32(v,v.shape()))
                return failed(Code::invalid_argument,"RMSProp group checkpoint tensors must be finite F32 with matching shapes");
            if (!gradients.empty()) {
                const auto g=gn.find(parameter.name);
                if (g==gn.end() || !finite_f32(gradients[g->second].tensor,v.shape()))
                    return failed(Code::invalid_argument,"RMSProp group checkpoint gradient names or shapes differ");
            }
            mean_squares.push_back({parameter.name,v});
        }
        const auto step=std::to_string(group.step_count());
        return save({step,parameters,gradients,{},mean_squares},std::move(options));
    });
}

namespace {
checkpoint::Result<RestoredRMSPropGroup> restore_rmsprop_maps(TrainingCheckpoint saved,
    std::span<const RMSPropGroupEntryConfig> configs,OptimizerSchedule schedule) {
    return guarded_checkpoint([&]() -> checkpoint::Result<RestoredRMSPropGroup> {
        if (configs.empty() || names(configs).size()!=configs.size())
            return failed(Code::invalid_argument,"RMSProp group configs require nonempty unique names");
        std::size_t step=0;
        auto parsed=std::from_chars(saved.step.data(),saved.step.data()+saved.step.size(),step);
        if (parsed.ec!=std::errc{} || parsed.ptr!=saved.step.data()+saved.step.size())
            return failed(Code::invalid_format,"RMSProp group checkpoint step is not an unsigned integer");
        const auto pn=names(saved.parameters),vn=names(saved.second_moments),gn=names(saved.gradients);
        const auto n=configs.size();
        if (pn.size()!=n || vn.size()!=n || saved.parameters.size()!=n ||
            saved.second_moments.size()!=n || !saved.first_moments.empty() ||
            (!saved.gradients.empty() && (gn.size()!=n || saved.gradients.size()!=n)))
            return failed(Code::invalid_format,"RMSProp group checkpoint named maps differ");
        std::vector<std::array<std::size_t,3>> indices;indices.reserve(n);
        for (const auto& config:configs) {
            const auto p=pn.find(config.name),v=vn.find(config.name),g=gn.find(config.name);
            if (p==pn.end() || v==vn.end() || (!saved.gradients.empty() && g==gn.end()))
                return failed(Code::invalid_format,"RMSProp group checkpoint named maps differ");
            indices.push_back({p->second,v->second,g==gn.end()?0:g->second});
        }
        std::vector<RMSProp> states;states.reserve(n);
        std::vector<checkpoint::NamedTensor> parameters,gradients;
        parameters.reserve(n);gradients.reserve(saved.gradients.size());
        for (std::size_t i=0;i<n;++i) {
            const auto& config=configs[i];const auto ix=indices[i];
            auto& param=saved.parameters[ix[0]];auto& v=saved.second_moments[ix[1]].tensor;
            if (!finite_f32(param.tensor.view(),v.shape()) ||
                (!saved.gradients.empty() && !finite_f32(saved.gradients[ix[2]].tensor.view(),v.shape())))
                return failed(Code::invalid_format,"RMSProp group checkpoint tensors must be finite F32 with matching shapes");
            auto state=RMSProp::from_state(std::move(v),step,config.learning_rate,
                config.decay,config.epsilon,config.weight_decay);
            if (!state) return failed(Code::invalid_format,state.error().message);
            states.push_back(std::move(*state));parameters.push_back(std::move(param));
            if (!saved.gradients.empty()) gradients.push_back(std::move(saved.gradients[ix[2]]));
        }
        auto optimizer=ScheduledRMSPropGroup::from_optimizers(std::move(states),std::move(schedule));
        if (!optimizer) return failed(Code::invalid_format,optimizer.error().message);
        return RestoredRMSPropGroup{std::move(*optimizer),std::move(parameters),std::move(gradients)};
    });
}

} // namespace

checkpoint::Result<RestoredRMSPropGroup> load_rmsprop_group(cx::Bytes image,
    std::span<const RMSPropGroupEntryConfig> configs, OptimizerSchedule schedule,
    checkpoint::LoadLimits limits, gguf::Limits gguf_limits) {
    return guarded_checkpoint([&]() -> checkpoint::Result<RestoredRMSPropGroup> {
        auto saved=training_checkpoint::load(image,limits,gguf_limits);
        if (!saved) return std::unexpected(saved.error());
        return restore_rmsprop_maps(std::move(*saved),configs,std::move(schedule));
    });
}

checkpoint::Result<cx::Buffer> save_weighted_accumulator(const WeightedGradientAccumulator& accumulator,
    std::span<const std::string_view> ordered_names,GgufWriteOptions options) {
    return guarded_checkpoint([&]() -> checkpoint::Result<cx::Buffer> {
        auto sums=accumulator.weighted_sums();
        if (!sums) return failed(Code::invalid_argument,sums.error().message);
        if (!accumulator.microbatches() || sums->size()!=ordered_names.size())
            return failed(Code::invalid_argument,"Weighted accumulator checkpoint requires nonempty matching names");
        std::vector<checkpoint::NamedTensorView> views;views.reserve(sums->size());
        for (std::size_t i=0;i<sums->size();++i)
            views.push_back({std::string(ordered_names[i]),(*sums)[i].view()});
        if (names(views).size()!=views.size())
            return failed(Code::duplicate_name,"Weighted accumulator checkpoint names must be nonempty and unique");
        const auto step=std::string("weighted-gradient/1:")+std::to_string(accumulator.microbatches())
            +":"+std::to_string(accumulator.total_weight());
        return checkpoint::save(step,views,std::move(options));
    });
}
checkpoint::Result<WeightedGradientAccumulator> load_weighted_accumulator(cx::Bytes image,
    std::span<const std::string_view> ordered_names,checkpoint::LoadLimits limits,gguf::Limits gguf_limits) {
    return guarded_checkpoint([&]() -> checkpoint::Result<WeightedGradientAccumulator> {
        auto saved=checkpoint::load(image,limits,gguf_limits);if(!saved)return std::unexpected(saved.error());
        constexpr std::string_view prefix="weighted-gradient/1:";
        std::string_view step=saved->step;
        if (!step.starts_with(prefix))return failed(Code::invalid_format,"Wrong weighted accumulator checkpoint type");
        step.remove_prefix(prefix.size());const auto sep=step.find(':');
        if (sep==std::string_view::npos)return failed(Code::invalid_format,"Wrong weighted accumulator counters");
        std::size_t count=0,weight=0;
        const auto c=std::from_chars(step.data(),step.data()+sep,count);
        const auto w=std::from_chars(step.data()+sep+1,step.data()+step.size(),weight);
        if (c.ec!=std::errc{} || c.ptr!=step.data()+sep || w.ec!=std::errc{} || w.ptr!=step.data()+step.size() || !count)
            return failed(Code::invalid_format,"Wrong weighted accumulator counters");
        const auto index=names(saved->tensors);
        if (ordered_names.empty() || index.size()!=ordered_names.size() || saved->tensors.size()!=ordered_names.size())
            return failed(Code::invalid_format,"Weighted accumulator checkpoint named map differs");
        std::map<std::string_view,bool> seen;
        std::vector<TensorView> views;views.reserve(ordered_names.size());
        for (const auto name:ordered_names) {
            const auto p=index.find(name);
            if (p==index.end() || !seen.emplace(name,true).second)
                return failed(Code::invalid_format,"Weighted accumulator checkpoint named map differs");
            views.push_back(saved->tensors[p->second].tensor.view());
        }
        auto result=WeightedGradientAccumulator::from_sums(views,count,weight);
        if (!result)return failed(Code::invalid_format,result.error().message);
        return std::move(*result);
    });
}

checkpoint::Result<cx::Buffer> save_accumulated_adamw_group(const ScheduledAdamWGroup& group,
    std::span<const checkpoint::NamedTensorView> parameters,
    const WeightedGradientAccumulator& accumulator,GgufWriteOptions options) {
    return guarded_checkpoint([&]() -> checkpoint::Result<cx::Buffer> {
        const auto states=group.optimizers();
        if (states.empty() || parameters.size()!=states.size() || names(parameters).size()!=parameters.size())
            return failed(Code::invalid_argument,"Accumulated AdamW parameters differ");
        auto sums=accumulator.weighted_sums();if(!sums)return failed(Code::invalid_argument,sums.error().message);
        if (accumulator.microbatches() ? sums->size()!=states.size() : !sums->empty())
            return failed(Code::invalid_argument,"Accumulated AdamW gradient count differs");
        std::vector<checkpoint::NamedTensorView> first,second,pending;
        first.reserve(states.size());second.reserve(states.size());pending.reserve(sums->size());
        for (std::size_t i=0;i<states.size();++i) {
            const auto& p=parameters[i];const auto m=states[i].first_moment(),v=states[i].second_moment();
            if (!finite_f32(p.tensor,m.shape()) || !finite_f32(m,m.shape()) || !finite_f32(v,m.shape()))
                return failed(Code::invalid_argument,"Accumulated AdamW parameters and moments must match finite F32 shapes");
            if (!sums->empty()) {
                if ((*sums)[i].shape()!=m.shape())
                    return failed(Code::invalid_argument,"Accumulated AdamW pending gradient shape differs");
                pending.push_back({p.name,(*sums)[i].view()});
            }
            first.push_back({p.name,m});second.push_back({p.name,v});
        }
        const auto step=std::string("adamw-accumulated/1:")+std::to_string(group.step_count())+
            ":"+std::to_string(accumulator.microbatches())+":"+std::to_string(accumulator.total_weight());
        return save({step,parameters,pending,first,second},std::move(options));
    });
}
checkpoint::Result<RestoredAccumulatedAdamWGroup> load_accumulated_adamw_group(cx::Bytes image,
    std::span<const AdamWGroupEntryConfig> configs,OptimizerSchedule schedule,
    checkpoint::LoadLimits limits,gguf::Limits gguf_limits) {
    return guarded_checkpoint([&]() -> checkpoint::Result<RestoredAccumulatedAdamWGroup> {
        auto saved=training_checkpoint::load(image,limits,gguf_limits);
        if(!saved)return std::unexpected(saved.error());
        constexpr std::string_view prefix="adamw-accumulated/1:";
        std::string_view fields=saved->step;
        if(!fields.starts_with(prefix))return failed(Code::invalid_format,"Wrong accumulated AdamW checkpoint type");
        fields.remove_prefix(prefix.size());
        std::array<std::size_t,3> counters{};
        for(std::size_t i=0;i<counters.size();++i) {
            const auto sep=fields.find(':');
            if((i+1<counters.size())!=(sep!=std::string_view::npos))
                return failed(Code::invalid_format,"Wrong accumulated AdamW counters");
            const auto token=fields.substr(0,sep);
            const auto parsed=std::from_chars(token.data(),token.data()+token.size(),counters[i]);
            if(parsed.ec!=std::errc{} || parsed.ptr!=token.data()+token.size())
                return failed(Code::invalid_format,"Wrong accumulated AdamW counters");
            if(sep!=std::string_view::npos)fields.remove_prefix(sep+1);
        }
        if(configs.empty() || names(configs).size()!=configs.size())
            return failed(Code::invalid_argument,"Accumulated AdamW configs require unique names");
        auto pending=std::move(saved->gradients);saved->gradients.clear();
        const auto index=names(pending),params=names(saved->parameters);
        if((counters[1] && (pending.size()!=configs.size() || index.size()!=configs.size())) ||
            (!counters[1] && !pending.empty()))
            return failed(Code::invalid_format,"Accumulated AdamW pending gradient names differ");
        std::vector<TensorView> views;views.reserve(pending.size());
        if(!pending.empty())for(const auto& config:configs) {
            const auto p=params.find(config.name),g=index.find(config.name);
            if(p==params.end() || g==index.end() ||
                saved->parameters[p->second].tensor.shape()!=pending[g->second].tensor.shape())
                return failed(Code::invalid_format,"Accumulated AdamW pending gradient shape or name differs");
            views.push_back(pending[g->second].tensor.view());
        }
        auto accumulator=WeightedGradientAccumulator::from_sums(views,counters[1],counters[2]);
        if(!accumulator)return failed(Code::invalid_format,accumulator.error().message);
        saved->step=std::to_string(counters[0]);
        auto restored=restore_adamw_maps(std::move(*saved),configs,std::move(schedule));
        if(!restored)return std::unexpected(restored.error());
        return RestoredAccumulatedAdamWGroup{std::move(restored->optimizer),std::move(restored->parameters),std::move(*accumulator)};
    });
}

checkpoint::Result<cx::Buffer> save_accumulated_momentum_group(const ScheduledMomentumSGDGroup& group,
    std::span<const checkpoint::NamedTensorView> parameters,
    const WeightedGradientAccumulator& accumulator,GgufWriteOptions options) {
    return guarded_checkpoint([&]() -> checkpoint::Result<cx::Buffer> {
        const auto states=group.optimizers();
        if (states.empty() || parameters.size()!=states.size() || names(parameters).size()!=parameters.size())
            return failed(Code::invalid_argument,"Accumulated MomentumSGD parameters differ");
        auto sums=accumulator.weighted_sums();if(!sums)return failed(Code::invalid_argument,sums.error().message);
        if (accumulator.microbatches() ? sums->size()!=states.size() : !sums->empty())
            return failed(Code::invalid_argument,"Accumulated MomentumSGD gradient count differs");
        std::vector<checkpoint::NamedTensorView> first,pending;
        first.reserve(states.size());pending.reserve(sums->size());
        for (std::size_t i=0;i<states.size();++i) {
            const auto& p=parameters[i];const auto m=states[i].velocity();
            if (!finite_f32(p.tensor,m.shape()) || !finite_f32(m,m.shape()))
                return failed(Code::invalid_argument,"Accumulated MomentumSGD parameters and velocities must match finite F32 shapes");
            if (!sums->empty()) {
                if ((*sums)[i].shape()!=m.shape())
                    return failed(Code::invalid_argument,"Accumulated MomentumSGD pending gradient shape differs");
                pending.push_back({p.name,(*sums)[i].view()});
            }
            first.push_back({p.name,m});
        }
        const auto step=std::string("momentum-accumulated/1:")+std::to_string(group.step_count())+
            ":"+std::to_string(accumulator.microbatches())+":"+std::to_string(accumulator.total_weight());
        return save({step,parameters,pending,first,{}},std::move(options));
    });
}
checkpoint::Result<RestoredAccumulatedMomentumGroup> load_accumulated_momentum_group(cx::Bytes image,
    std::span<const MomentumGroupEntryConfig> configs,OptimizerSchedule schedule,
    checkpoint::LoadLimits limits,gguf::Limits gguf_limits) {
    return guarded_checkpoint([&]() -> checkpoint::Result<RestoredAccumulatedMomentumGroup> {
        auto saved=training_checkpoint::load(image,limits,gguf_limits);
        if(!saved)return std::unexpected(saved.error());
        constexpr std::string_view prefix="momentum-accumulated/1:";
        std::string_view fields=saved->step;
        if(!fields.starts_with(prefix))return failed(Code::invalid_format,"Wrong accumulated MomentumSGD checkpoint type");
        fields.remove_prefix(prefix.size());
        std::array<std::size_t,3> counters{};
        for(std::size_t i=0;i<counters.size();++i) {
            const auto sep=fields.find(':');
            if((i+1<counters.size())!=(sep!=std::string_view::npos))
                return failed(Code::invalid_format,"Wrong accumulated MomentumSGD counters");
            const auto token=fields.substr(0,sep);
            const auto parsed=std::from_chars(token.data(),token.data()+token.size(),counters[i]);
            if(parsed.ec!=std::errc{} || parsed.ptr!=token.data()+token.size())
                return failed(Code::invalid_format,"Wrong accumulated MomentumSGD counters");
            if(sep!=std::string_view::npos)fields.remove_prefix(sep+1);
        }
        if(configs.empty() || names(configs).size()!=configs.size())
            return failed(Code::invalid_argument,"Accumulated MomentumSGD configs require unique names");
        auto pending=std::move(saved->gradients);saved->gradients.clear();
        const auto index=names(pending),params=names(saved->parameters);
        if((counters[1] && (pending.size()!=configs.size() || index.size()!=configs.size())) ||
            (!counters[1] && !pending.empty()))
            return failed(Code::invalid_format,"Accumulated MomentumSGD pending gradient names differ");
        std::vector<TensorView> views;views.reserve(pending.size());
        if(!pending.empty())for(const auto& config:configs) {
            const auto p=params.find(config.name),g=index.find(config.name);
            if(p==params.end() || g==index.end() ||
                saved->parameters[p->second].tensor.shape()!=pending[g->second].tensor.shape())
                return failed(Code::invalid_format,"Accumulated MomentumSGD pending gradient shape or name differs");
            views.push_back(pending[g->second].tensor.view());
        }
        auto accumulator=WeightedGradientAccumulator::from_sums(views,counters[1],counters[2]);
        if(!accumulator)return failed(Code::invalid_format,accumulator.error().message);
        saved->step=std::to_string(counters[0]);
        auto restored=restore_momentum_maps(std::move(*saved),configs,std::move(schedule));
        if(!restored)return std::unexpected(restored.error());
        return RestoredAccumulatedMomentumGroup{std::move(restored->optimizer),std::move(restored->parameters),std::move(*accumulator)};
    });
}

checkpoint::Result<cx::Buffer> save_accumulated_rmsprop_group(const ScheduledRMSPropGroup& group,
    std::span<const checkpoint::NamedTensorView> parameters,
    const WeightedGradientAccumulator& accumulator,GgufWriteOptions options) {
    return guarded_checkpoint([&]() -> checkpoint::Result<cx::Buffer> {
        const auto states=group.optimizers();
        if (states.empty() || parameters.size()!=states.size() || names(parameters).size()!=parameters.size())
            return failed(Code::invalid_argument,"Accumulated RMSProp parameters differ");
        auto sums=accumulator.weighted_sums();if(!sums)return failed(Code::invalid_argument,sums.error().message);
        if (accumulator.microbatches() ? sums->size()!=states.size() : !sums->empty())
            return failed(Code::invalid_argument,"Accumulated RMSProp gradient count differs");
        std::vector<checkpoint::NamedTensorView> second,pending;
        second.reserve(states.size());pending.reserve(sums->size());
        for (std::size_t i=0;i<states.size();++i) {
            const auto& p=parameters[i];const auto m=states[i].mean_square();
            if (!finite_f32(p.tensor,m.shape()) || !finite_f32(m,m.shape()))
                return failed(Code::invalid_argument,"Accumulated RMSProp parameters and running squares must match finite F32 shapes");
            if (!sums->empty()) {
                if ((*sums)[i].shape()!=m.shape())
                    return failed(Code::invalid_argument,"Accumulated RMSProp pending gradient shape differs");
                pending.push_back({p.name,(*sums)[i].view()});
            }
            second.push_back({p.name,m});
        }
        const auto step=std::string("rmsprop-accumulated/1:")+std::to_string(group.step_count())+
            ":"+std::to_string(accumulator.microbatches())+":"+std::to_string(accumulator.total_weight());
        return save({step,parameters,pending,{},second},std::move(options));
    });
}
checkpoint::Result<RestoredAccumulatedRMSPropGroup> load_accumulated_rmsprop_group(cx::Bytes image,
    std::span<const RMSPropGroupEntryConfig> configs,OptimizerSchedule schedule,
    checkpoint::LoadLimits limits,gguf::Limits gguf_limits) {
    return guarded_checkpoint([&]() -> checkpoint::Result<RestoredAccumulatedRMSPropGroup> {
        auto saved=training_checkpoint::load(image,limits,gguf_limits);
        if(!saved)return std::unexpected(saved.error());
        constexpr std::string_view prefix="rmsprop-accumulated/1:";
        std::string_view fields=saved->step;
        if(!fields.starts_with(prefix))return failed(Code::invalid_format,"Wrong accumulated RMSProp checkpoint type");
        fields.remove_prefix(prefix.size());
        std::array<std::size_t,3> counters{};
        for(std::size_t i=0;i<counters.size();++i) {
            const auto sep=fields.find(':');
            if((i+1<counters.size())!=(sep!=std::string_view::npos))
                return failed(Code::invalid_format,"Wrong accumulated RMSProp counters");
            const auto token=fields.substr(0,sep);
            const auto parsed=std::from_chars(token.data(),token.data()+token.size(),counters[i]);
            if(parsed.ec!=std::errc{} || parsed.ptr!=token.data()+token.size())
                return failed(Code::invalid_format,"Wrong accumulated RMSProp counters");
            if(sep!=std::string_view::npos)fields.remove_prefix(sep+1);
        }
        if(configs.empty() || names(configs).size()!=configs.size())
            return failed(Code::invalid_argument,"Accumulated RMSProp configs require unique names");
        auto pending=std::move(saved->gradients);saved->gradients.clear();
        const auto index=names(pending),params=names(saved->parameters);
        if((counters[1] && (pending.size()!=configs.size() || index.size()!=configs.size())) ||
            (!counters[1] && !pending.empty()))
            return failed(Code::invalid_format,"Accumulated RMSProp pending gradient names differ");
        std::vector<TensorView> views;views.reserve(pending.size());
        if(!pending.empty())for(const auto& config:configs) {
            const auto p=params.find(config.name),g=index.find(config.name);
            if(p==params.end() || g==index.end() ||
                saved->parameters[p->second].tensor.shape()!=pending[g->second].tensor.shape())
                return failed(Code::invalid_format,"Accumulated RMSProp pending gradient shape or name differs");
            views.push_back(pending[g->second].tensor.view());
        }
        auto accumulator=WeightedGradientAccumulator::from_sums(views,counters[1],counters[2]);
        if(!accumulator)return failed(Code::invalid_format,accumulator.error().message);
        saved->step=std::to_string(counters[0]);
        auto restored=restore_rmsprop_maps(std::move(*saved),configs,std::move(schedule));
        if(!restored)return std::unexpected(restored.error());
        return RestoredAccumulatedRMSPropGroup{std::move(restored->optimizer),std::move(restored->parameters),std::move(*accumulator)};
    });
}

} // namespace cx::tensor::training_checkpoint
