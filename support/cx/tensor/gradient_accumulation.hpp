#pragma once
#include "autograd.hpp"
namespace cx::tensor {
class GradientAccumulator {
public:
    Result<void> accumulate(std::span<const TensorView>);
    Result<void> accumulate_graph(const Graph&,std::span<const InputBinding>,NodeId loss,
        std::span<const NodeId> parameters,std::stop_token={});
    Result<std::vector<Tensor>> mean() const;
    std::size_t microbatches() const noexcept{return count_;}
    void clear() noexcept{sum_.clear();count_=0;}
private:
    std::vector<Tensor> sum_;
    std::size_t count_=0;
};
}
