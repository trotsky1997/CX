#pragma once
#include "tensor.hpp"
#include "convolution.hpp"
#include "pool.hpp"
#include "convolution_transpose.hpp"
#include "resize2d.hpp"
#include <optional>
#include <span>
#include <stop_token>
#include <vector>

namespace cx::tensor {

using NodeId = std::uint32_t;
enum class GraphOp { input, constant, add, sub, mul, div, matmul, relu, sum, sigmoid, silu, gelu, tanh, softmax, layer_norm, rms_norm, multihead_attention,
                     conv2d, transpose, reshape, mean, max_pool2d, average_pool2d, conv_transpose2d, group_norm, batch_norm, dropout,
                     resize_nearest, resize_bilinear, log_softmax, tensordot };
struct GraphParameters {
    std::optional<std::size_t> axis;
    float epsilon = 1e-5f;
    bool causal = false;
    std::size_t causal_offset = 0;
    Conv2DOptions convolution{};
    // Transpose is an explicit permutation; reshape is an exact logical shape,
    // including {} for a scalar. No inferred/sentinel extent is synthesized.
    Shape permutation;
    Shape reshape_shape;
    // Mean uses axis (missing = all dimensions) and keep_dims. Sum retains its
    // original all-dimension scalar behavior for existing graph callers.
    bool keep_dims = false;
    Pool2dOptions pooling{};
    ConvTranspose2DOptions transposed_convolution{};
    Resize2dOptions resize{};
    std::size_t groups = 1;
    std::uint32_t seed = 0;
    float dropout_rate = 0;
    bool training = true;
    Shape axes_a, axes_b;
};
struct GraphNode {
    GraphOp op;
    std::vector<NodeId> inputs;
    DType dtype = DType::f32;
    Shape shape;
    std::optional<Tensor> constant;
    GraphParameters parameters{};
};
struct InputBinding { NodeId node; TensorView value; };

class Graph {
    std::vector<GraphNode> nodes_;
    std::size_t max_nodes_;
public:
    explicit Graph(std::size_t max_nodes = 65536) : max_nodes_(max_nodes) {}
    Result<NodeId> input(DType, Shape);
    Result<NodeId> constant(Tensor);
    Result<NodeId> operation(GraphOp op, std::span<const NodeId> inputs) { return operation(op, inputs, {}); }
    Result<NodeId> operation(GraphOp, std::span<const NodeId>, GraphParameters);
    std::span<const GraphNode> nodes() const noexcept { return nodes_; }
    Result<std::vector<Tensor>> execute(std::span<const InputBinding>,
                                        std::span<const NodeId> outputs,
                                        std::stop_token = {}) const;
};

} // namespace cx::tensor
