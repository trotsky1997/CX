// SPDX-License-Identifier: Apache-2.0
#include "parameter_group_adamw.hpp"

#include <charconv>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#include <utility>

namespace cx::tensor {
namespace {
template<class T>
T take(Result<T> result) {
    return std::move(result).value();
}

Tensor copy_view(TensorView view) {
    return take(pack(std::move(view)));
}

using Named = checkpoint::NamedTensor;
using TensorMap = std::map<std::string, Tensor>;

TensorMap collect(std::vector<Named> tensors) {
    TensorMap result;
    for (auto& entry : tensors) {
        auto& [name, tensor] = entry;
        if (name.empty() || !result.emplace(name, std::move(tensor)).second)
            throw std::invalid_argument("empty or duplicate tensor name");
    }
    return result;
}

Tensor take_named(TensorMap& tensors, const std::string& name) {
    auto it = tensors.find(name);
    if (it == tensors.end()) throw std::invalid_argument("missing tensor: " + name);
    Tensor tensor = std::move(it->second);
    tensors.erase(it);
    return tensor;
}

void check_configs(const std::vector<AdamWGroupConfig>& configs) {
    if (configs.empty()) throw std::invalid_argument("no parameter groups");
    std::set<std::string> groups, parameters;
    for (const auto& config : configs) {
        if (config.name.empty() || !groups.insert(config.name).second || config.parameters.empty())
            throw std::invalid_argument("empty or duplicate group");
        for (const auto& name : config.parameters)
            if (name.empty() || !parameters.insert(name).second)
                throw std::invalid_argument("empty or duplicate parameter name");
    }
}

std::size_t parse_step(const std::string& text) {
    std::size_t value = 0;
    const auto end = text.data() + text.size();
    const auto parsed = std::from_chars(text.data(), end, value);
    if (parsed.ec != std::errc{} || parsed.ptr != end)
        throw std::invalid_argument("invalid checkpoint step");
    return value;
}
} // namespace

struct ParameterGroupAdamW::Impl {
    struct Entry {
        std::string name;
        std::size_t group;
        Tensor parameter;
        AdamW optimizer;
    };
    std::vector<AdamWGroupConfig> configs;
    std::vector<Entry> entries;
    std::size_t steps = 0;
};

ParameterGroupAdamW::ParameterGroupAdamW(std::unique_ptr<Impl> impl)
    : impl_(std::move(impl)) {}
ParameterGroupAdamW::~ParameterGroupAdamW() = default;
ParameterGroupAdamW::ParameterGroupAdamW(ParameterGroupAdamW&&) noexcept = default;
ParameterGroupAdamW& ParameterGroupAdamW::operator=(ParameterGroupAdamW&&) noexcept = default;

ParameterGroupAdamW::ParameterGroupAdamW(std::vector<AdamWGroupConfig> configs,
                                         std::vector<Named> parameters)
    : impl_(std::make_unique<Impl>()) {
    check_configs(configs);
    auto tensors = collect(std::move(parameters));
    impl_->configs = std::move(configs);
    for (std::size_t g = 0; g < impl_->configs.size(); ++g) {
        const auto& config = impl_->configs[g];
        for (const auto& name : config.parameters) {
            auto parameter = take_named(tensors, name);
            auto optimizer = take(AdamW::create(std::as_const(parameter).view(),
                config.learning_rate, config.beta1, config.beta2, config.epsilon,
                config.weight_decay));
            impl_->entries.push_back({name, g, std::move(parameter), std::move(optimizer)});
        }
    }
    if (!tensors.empty()) throw std::invalid_argument("ungrouped parameter");
}

void ParameterGroupAdamW::step(const std::vector<AdamWGradient>& gradients) {
    if (impl_->steps == std::numeric_limits<std::size_t>::max())
        throw std::overflow_error("AdamW step overflow");
    std::map<std::string, TensorView> by_name;
    for (const auto& gradient : gradients)
        if (!by_name.emplace(gradient.name, gradient.gradient).second)
            throw std::invalid_argument("duplicate gradient: " + gradient.name);
    if (by_name.size() != impl_->entries.size())
        throw std::invalid_argument("gradient count mismatch");

    // Stage both moments and parameters. The original entries remain intact
    // even if a later gradient fails validation or allocation.
    std::vector<Impl::Entry> pending;
    pending.reserve(impl_->entries.size());
    for (const auto& entry : impl_->entries) {
        auto it = by_name.find(entry.name);
        if (it == by_name.end()) throw std::invalid_argument("missing gradient: " + entry.name);
        const auto& config = impl_->configs[entry.group];
        auto first = copy_view(entry.optimizer.first_moment());
        auto second = copy_view(entry.optimizer.second_moment());
        auto optimizer = take(AdamW::from_state(std::move(first), std::move(second),
            entry.optimizer.step_count(), config.learning_rate, config.beta1,
            config.beta2, config.epsilon, config.weight_decay));
        auto parameter = take(optimizer.step(entry.parameter.view(), it->second));
        pending.push_back({entry.name, entry.group, std::move(parameter), std::move(optimizer)});
    }
    impl_->entries.swap(pending);
    ++impl_->steps;
}

std::size_t ParameterGroupAdamW::step_count() const noexcept { return impl_->steps; }
TensorView ParameterGroupAdamW::parameter(const std::string& name) const & {
    for (const auto& entry : impl_->entries)
        if (entry.name == name) return entry.parameter.view();
    throw std::invalid_argument("unknown parameter: " + name);
}
const std::vector<AdamWGroupConfig>& ParameterGroupAdamW::configs() const & noexcept {
    return impl_->configs;
}

training_checkpoint::TrainingCheckpoint ParameterGroupAdamW::checkpoint() const {
    training_checkpoint::TrainingCheckpoint result;
    result.step = std::to_string(impl_->steps);
    for (const auto& entry : impl_->entries) {
        result.parameters.push_back({entry.name, take(entry.parameter.clone())});
        result.first_moments.push_back({entry.name, copy_view(entry.optimizer.first_moment())});
        result.second_moments.push_back({entry.name, copy_view(entry.optimizer.second_moment())});
    }
    return result;
}

ParameterGroupAdamW ParameterGroupAdamW::restore(std::vector<AdamWGroupConfig> configs,
    training_checkpoint::TrainingCheckpoint checkpoint) {
    check_configs(configs);
    auto steps = parse_step(checkpoint.step);
    if (!checkpoint.gradients.empty()) {
        auto gradients = collect(std::move(checkpoint.gradients));
        std::set<std::string> expected;
        for (const auto& config : configs)
            expected.insert(config.parameters.begin(), config.parameters.end());
        if (gradients.size() != expected.size()) throw std::invalid_argument("gradient count mismatch");
        for (const auto& name : expected)
            if (!gradients.count(name)) throw std::invalid_argument("unknown gradient name");
    }
    auto parameters = collect(std::move(checkpoint.parameters));
    auto first = collect(std::move(checkpoint.first_moments));
    auto second = collect(std::move(checkpoint.second_moments));
    auto impl = std::make_unique<Impl>();
    impl->configs = std::move(configs);
    impl->steps = steps;
    for (std::size_t g = 0; g < impl->configs.size(); ++g) {
        const auto& config = impl->configs[g];
        for (const auto& name : config.parameters) {
            auto parameter = take_named(parameters, name);
            auto m = take_named(first, name);
            auto v = take_named(second, name);
            // Validate the parameter and configuration with the same checks
            // used for new optimizers before adopting checkpoint moments.
            auto initial_state = take(AdamW::create(std::as_const(parameter).view(),
                config.learning_rate, config.beta1, config.beta2, config.epsilon,
                config.weight_decay));
            (void)initial_state;
            if (m.shape() != parameter.shape() || v.shape() != parameter.shape() ||
                m.dtype() != parameter.dtype() || v.dtype() != parameter.dtype())
                throw std::invalid_argument("checkpoint moment shape or dtype mismatch");
            auto optimizer = take(AdamW::from_state(std::move(m), std::move(v), steps,
                config.learning_rate, config.beta1, config.beta2, config.epsilon,
                config.weight_decay));
            impl->entries.push_back({name, g, std::move(parameter), std::move(optimizer)});
        }
    }
    if (!parameters.empty() || !first.empty() || !second.empty())
        throw std::invalid_argument("unexpected checkpoint tensor");
    return ParameterGroupAdamW(std::move(impl));
}

} // namespace cx::tensor
