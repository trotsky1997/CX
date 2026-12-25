#pragma once
#include "autograd.hpp"
namespace cx::tensor {
 // Positive-weight mean of finite F32 microbatch gradients. Weight is the
 // number of supervised examples/tokens represented by an already-mean loss.
 // Unweighted GradientAccumulator uses a weight of one per microbatch.
class WeightedGradientAccumulator {
public:
    Result<void> accumulate(std::span<const TensorView>, std::size_t weight,
        std::stop_token = {});
    Result<void> accumulate_graph(const Graph&, std::span<const InputBinding>,
        NodeId loss, std::span<const NodeId> parameters, std::size_t weight,
        std::stop_token = {});
    Result<void> accumulate_graph_seeded(const Graph&, std::span<const InputBinding>,
        NodeId output, TensorView seed, std::span<const NodeId> parameters,
        std::size_t weight, std::stop_token = {});
    Result<std::vector<Tensor>> mean() const;
    // Merge complete local microbatch partitions without rounding to means.
    // Source remains intact; caller must not merge the same partition twice.
    Result<void> merge(const WeightedGradientAccumulator&,std::stop_token={});
    // Exact owning F64 weighted sums, not rounded F32 means.
    Result<std::vector<Tensor>> weighted_sums() const;
    static Result<WeightedGradientAccumulator> from_sums(
        std::span<const TensorView> sums,std::size_t microbatches,std::size_t total_weight);
    std::size_t microbatches() const noexcept { return count_; }
    std::size_t total_weight() const noexcept { return weight_; }
    void clear() noexcept { sums_.clear(); count_=0; weight_=0; }
private:
    struct Accumulated { Shape shape; std::vector<double> values; };
    std::vector<Accumulated> sums_;
    std::size_t count_=0, weight_=0;
};
// Equal-microbatch mean using the same finite F64 accumulation contract,
// avoiding F32 temporary overflow and cancellation loss.
class GradientAccumulator {
    WeightedGradientAccumulator accumulated_;
public:
    GradientAccumulator()=default;
    GradientAccumulator(const GradientAccumulator&)=delete;
    GradientAccumulator& operator=(const GradientAccumulator&)=delete;
    GradientAccumulator(GradientAccumulator&&) noexcept=default;
    GradientAccumulator& operator=(GradientAccumulator&&) noexcept=default;
    Result<void> accumulate(std::span<const TensorView>);
    Result<void> accumulate(std::span<const TensorView>,std::stop_token);
    Result<void> accumulate_graph(const Graph&,std::span<const InputBinding>,NodeId loss,
        std::span<const NodeId> parameters,std::stop_token={});
    Result<void> accumulate_graph_seeded(const Graph&,std::span<const InputBinding>,NodeId output,
        TensorView seed,std::span<const NodeId> parameters,std::stop_token={});
    Result<std::vector<Tensor>> mean() const;
    std::size_t microbatches() const noexcept{return accumulated_.microbatches();}
    void clear() noexcept{accumulated_.clear();}
};
}
