#pragma once
#include "tensor.hpp"
#include "convolution.hpp"
#include "pool.hpp"
#include "convolution_transpose.hpp"
#include "resize2d.hpp"
#include "tensor_gated_feed_forward.hpp"
#include "training_batch.hpp"
#include "loss.hpp"
#include <optional>
#include <span>
#include <stop_token>
#include <vector>

namespace cx::tensor {

using NodeId = std::uint32_t;
enum class GraphOp { input, constant, add, sub, mul, div, matmul, relu, sum, sigmoid, silu, gelu, tanh, softmax, layer_norm, rms_norm, multihead_attention,
                     conv2d, transpose, reshape, mean, max_pool2d, average_pool2d, conv_transpose2d, group_norm, batch_norm, dropout,
                     resize_nearest, resize_bilinear, log_softmax, tensordot, exp, sqrt, log, maximum, minimum, reduce_max, reduce_min, neg, concatenate, stack, pad, slice, tile, repeat_interleave, broadcast_to, index_select, gather, scatter_add, slice_assign, where, eq, ne, lt, le, gt, ge, isfinite, isnan, l2_norm, cosine_similarity, dot, sort_values, top_k_values, mean_squared_error, mean_huber_loss, mean_bce_with_logits, mean_absolute_error, l2_distance, l1_distance, masked_mean_squared_error, masked_huber_loss, pixel_shuffle, pixel_unshuffle, scatter_mean, rope, label_smoothed_cross_entropy, average_adaptive_pool2d, max_adaptive_pool2d, embedding, abs, clamp, log1p, expm1, scatter_sum, gru_cell, masked_sequence_cross_entropy, negative_log_likelihood, lstm_hidden, lstm_cell_state, layer_norm_affine, rms_norm_affine, cross_entropy };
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
    // Sum, mean, reduce_max and reduce_min use axis (missing = all dimensions) and keep_dims.
    // Default parameters preserve the original all-dimension scalar sum.
    // Explicitly keeping dimensions retains the reduced extent(s) as one.
    // l2_norm, cosine_similarity, dot and L1/L2 distance reduce one axis (missing = final axis).
    bool keep_dims = false;
    Pool2dOptions pooling{};
    ConvTranspose2DOptions transposed_convolution{};
    Resize2dOptions resize{};
    std::size_t groups = 1;
    std::uint32_t seed = 0;
    float dropout_rate = 0;
    bool training = true;
    Shape axes_a, axes_b;
    // Constant padding: one before/after extent per input dimension.
    Shape padding_before, padding_after;
    float padding_value = 0.0f;
    // Explicit axis, half-open range and positive stride for graph slicing.
    std::size_t slice_first = 0, slice_last = 0, slice_step = 1;
    // Tile repeats whole dimensions, with one repetition per input axis.
    Shape tile_repetitions;
    // Per-slice contiguous repetitions along the explicit repeat axis.
    Shape repeat_counts;
    // Exact target shape for explicit broadcast_to ({} denotes a scalar).
    Shape broadcast_target;
    // Owning constant index list along the explicit axis.
    std::vector<std::int64_t> selected_indices;
    // Gather interprets selected_indices in this exact row-major shape.
    Shape gather_indices_shape;
    // Stable value sort on one axis, default ascending.
    bool sort_descending = false;
    // Top-k requires an explicit count (zero is valid), default largest first.
    std::optional<std::size_t> top_k_count;
    bool top_k_smallest = false;
    // Mean Huber loss threshold, finite and strictly positive.
    float huber_delta = 1.0f;
    // Masked losses normally reject an empty included set.
    bool masked_empty_zero = false;
    // NCHW pixel rearrangement scale, strictly positive.
    std::size_t pixel_scale = 1;
    // Scatter sum/mean includes each original base value unless explicitly disabled.
    bool scatter_include_base = true;
    // Interleaved rotary position encoding; zero width is identity.
    std::size_t rotary_dimension = 0, rotary_position_offset = 0;
    double rotary_theta = 10000.0;
    // Owning class labels in row-major order with class axis removed.
    std::vector<std::optional<std::size_t>> class_targets;
    std::optional<std::size_t> ignored_class_id;
    float label_smoothing = 0;
    bool class_empty_zero = false;
    // Explicit adaptive NCHW spatial output extents.
    std::size_t adaptive_output_height = 0, adaptive_output_width = 0;
    // Token indices are selected_indices in this exact logical shape.
    Shape embedding_indices_shape;
    std::optional<std::int64_t> embedding_padding_idx;
    // Explicit finite inclusive elementwise bounds.
    std::optional<float> clamp_min, clamp_max;
    // With exactly five GRU inputs, choose the recurrent bias instead of input bias.
    bool gru_recurrent_bias_only = false;
    // Owning row-major sequence label IDs; mask is an actual graph U8 operand.
    std::vector<std::size_t> sequence_labels;
    // One owning ordinary cross entropy target ID per input row.
    std::vector<std::size_t> cross_entropy_labels;
    // One owning NLL target class ID per input row.
    std::vector<std::size_t> nll_labels;
    // With exactly six LSTM inputs, choose the recurrent rather than input bias.
    bool lstm_recurrent_bias_only = false;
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

// Graph counterparts to the native pre-normalized Transformer block.
struct GraphTransformerAttentionWeights { NodeId query, key, value, output; };
struct GraphTransformerFeedForward { NodeId up, down; ActivationOp activation=ActivationOp::gelu; };
struct GraphTransformerRotaryOptions {
    std::size_t dimension=0, position_offset=0;
    double theta=10000.0;
};
struct GraphTransformerBlockOptions {
    std::size_t query_heads=1, kv_heads=1, depth=1;
    float epsilon=1e-5f;
    bool causal=true;
    std::optional<NodeId> additive_mask;
    std::optional<GraphTransformerFeedForward> feed_forward;
    // Optional learned RMS scale for the attention pre-norm (Graph API).
    std::optional<NodeId> attention_scale;
    // Optional self-attention rotary transform on projected Q/K only.
    std::optional<GraphTransformerRotaryOptions> rotary;
};
struct GraphGatedTransformerWeights {
    GraphTransformerAttentionWeights attention;
    NodeId attention_norm, feed_forward_norm, gate, up, down;
};
struct GraphGatedTransformerOptions {
    std::size_t query_heads=1, kv_heads=1, depth=1;
    float epsilon=1e-5f;
    bool causal=true;
    std::optional<NodeId> additive_mask;
    GatedFeedForwardOp activation=GatedFeedForwardOp::swiglu;
    std::optional<GraphTransformerRotaryOptions> rotary;
};

class Graph {
    std::vector<GraphNode> nodes_;
    std::size_t max_nodes_;
public:
    explicit Graph(std::size_t max_nodes = 65536) : max_nodes_(max_nodes) {}
    Result<NodeId> input(DType, Shape);
    Result<NodeId> constant(Tensor);
    Result<NodeId> operation(GraphOp op, std::span<const NodeId> inputs) { return operation(op, inputs, {}); }
    Result<NodeId> operation(GraphOp, std::span<const NodeId>, GraphParameters);
    // Append an ordinary differentiable gated FFN subgraph, with the same
    // rank/shape contract as the native primitive; failures append nothing.
    Result<NodeId> gated_feed_forward(NodeId input, NodeId gate, NodeId up, NodeId down,
                                      GatedFeedForwardOp activation = GatedFeedForwardOp::swiglu);
    // Single-head rank-two/three attention, expanded into reshape +
    // multihead attention nodes. Rank-three masks index [batch,query,key].
    Result<NodeId> scaled_dot_product_attention(NodeId query, NodeId key, NodeId value,
        std::optional<NodeId> additive_mask = {}, bool causal = false,
        std::size_t causal_offset = 0);
    // Own a snapshot of the right-padding mask and labels from TrainingBatch.
    // The loss uses the existing masked sequence operation and finite F32 logits.
    Result<NodeId> training_batch_cross_entropy(NodeId logits, const TrainingBatch&,
        CrossEntropyOptions = {});
    // Embed the batch's owning I64 token snapshot. Do not globally suppress
    // pad-token gradients: actual occurrences of that ID may be supervised.
    Result<NodeId> training_batch_embedding(NodeId table, const TrainingBatch&);
    // Causal by default; owns a TrainingBatch additive padding/window mask
    // and uses native rank-four grouped-query attention and its VJP.
    Result<NodeId> training_batch_self_attention(NodeId query, NodeId key, NodeId value,
        const TrainingBatch&, AttentionMaskOptions = {true});
    // Apply the existing interleaved rotary transform independently to
    // each batch/head of F32 [batch,heads,time,features], preserving rank.
    Result<NodeId> multihead_rope(NodeId input, std::size_t rotary_dimension,
        std::size_t position_offset = 0, double theta = 10000.0);
    // Transformer projection layouts: [B,T,H*D] <-> [B,H,T,D].
    // Both append differentiable reshape/transpose nodes transactionally.
    Result<NodeId> split_attention_heads(NodeId projected, std::size_t heads);
    Result<NodeId> merge_attention_heads(NodeId heads_output);
    // Differentiable RMS pre-norm QKV/attention/output residual, optionally
    // followed by an RMS pre-norm two-projection feed-forward residual.
    Result<NodeId> transformer_block(NodeId input, GraphTransformerAttentionWeights,
        GraphTransformerBlockOptions = {});
    // Learned RMS scales and gated feed-forward, with the attention and
    // FFN residuals composed entirely of existing differentiable nodes.
    Result<NodeId> gated_transformer_block(NodeId input, GraphGatedTransformerWeights,
        GraphGatedTransformerOptions = {});
    // Attach an owned padding/local-window mask from the batch to a block.
    // Causality comes from block options; rotary offset does not move the
    // relative padding/window mask. Explicit additive_mask is not accepted.
    Result<NodeId> training_batch_transformer_block(NodeId input,
        GraphTransformerAttentionWeights, const TrainingBatch&,
        GraphTransformerBlockOptions = {}, std::optional<std::size_t> window = {},
        std::size_t max_mask_bytes = default_max_bytes);
    Result<NodeId> training_batch_gated_transformer_block(NodeId input,
        GraphGatedTransformerWeights, const TrainingBatch&,
        GraphGatedTransformerOptions = {}, std::optional<std::size_t> window = {},
        std::size_t max_mask_bytes = default_max_bytes);
    std::span<const GraphNode> nodes() const noexcept { return nodes_; }
    Result<std::vector<Tensor>> execute(std::span<const InputBinding>,
                                        std::span<const NodeId> outputs,
                                        std::stop_token = {}) const;
};

} // namespace cx::tensor
