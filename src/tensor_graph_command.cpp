#include "tensor_graph_command.hpp"
#include <cx/tensor/ggml_graph_bridge.hpp>
#include <cx/tensor/graph.hpp>
#include <cx/tensor/autograd.hpp>
#if defined(CX_WITH_TENSOR_CUDA)
#include <cx/tensor/cuda_graph.hpp>
#endif

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <span>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace cx {
namespace {
namespace t = cx::tensor;
constexpr std::size_t max_nodes = 256;
constexpr std::size_t max_rank = 8;
constexpr std::size_t max_elements = 1 << 20;
constexpr std::size_t max_total_elements = 1 << 22;

template<class T> T take_graph_result(t::Result<T> result) {
    if (!result) fail("tensor-graph", result.error().message);
    return std::move(*result);
}

string graph_name(const Json& value) {
    if (!value.is_string()) fail("tensor-input", "graph IDs must be strings");
    auto name = value.get<string>();
    if (name.empty() || name.size() > 128) fail("tensor-input", "invalid graph ID length");
    return name;
}

std::size_t graph_size(const Json& value) {
    if (!value.is_number_integer() || value < 0 || value > max_elements)
        fail("tensor-input", "expected a bounded nonnegative integer");
    return value.get<std::size_t>();
}

std::optional<t::GraphTransformerRotaryOptions> transformer_rotary_options(const Json& node) {
    if (!node.contains("rotaryDimension")) {
        if (node.contains("positionOffset") || node.contains("theta"))
            fail("tensor-input","Transformer positionOffset and theta require rotaryDimension");
        return {};
    }
    t::GraphTransformerRotaryOptions rotary;
    rotary.dimension=graph_size(node.at("rotaryDimension"));
    if (node.contains("positionOffset")) rotary.position_offset=graph_size(node.at("positionOffset"));
    if (node.contains("theta")) {
        const auto& value=node.at("theta");
        if (!value.is_number()) fail("tensor-input","Transformer rotary theta must be a finite positive number");
        rotary.theta=value.get<double>();
        if (!std::isfinite(rotary.theta) || rotary.theta<=0)
            fail("tensor-input","Transformer rotary theta must be a finite positive number");
    }
    return rotary;
}

struct GraphTrainingBatch {
    t::TrainingBatch batch;
    std::optional<std::size_t> window;
};
std::optional<GraphTrainingBatch> read_training_batch(const Json& node,std::size_t& total,bool attention) {
    if (!node.contains("trainingBatch")) return {};
    const auto& input=node.at("trainingBatch");
    if (!input.is_object() || !input.contains("sequences") || !input.at("sequences").is_array() ||
        !input.contains("vocabSize"))
        fail("tensor-input","trainingBatch requires sequences and vocabSize");
    for (auto it=input.begin();it!=input.end();++it)
        if (it.key()!="sequences" && it.key()!="vocabSize" && it.key()!="padId" && it.key()!="ignoreLabel" && it.key()!="window")
            fail("tensor-input","unknown trainingBatch field: "+it.key());
    const auto& sequences=input.at("sequences");
    if (sequences.size()>max_elements) fail("tensor-input","trainingBatch sequence count exceeds limit");
    t::TrainingBatchOptions opts;
    opts.vocab_size=graph_size(input.at("vocabSize"));
    if (input.contains("padId")) opts.pad_id=static_cast<std::int64_t>(graph_size(input.at("padId")));
    if (input.contains("ignoreLabel")) opts.ignore_label=graph_size(input.at("ignoreLabel"));
    if (!opts.vocab_size || static_cast<std::size_t>(opts.pad_id)>=opts.vocab_size || opts.ignore_label<opts.vocab_size)
        fail("tensor-input","trainingBatch vocabulary, padId or ignoreLabel is invalid");
    std::optional<std::size_t> window;
    if (input.contains("window")) {
        if (!attention) fail("tensor-input","trainingBatch window is only supported for Transformer attention");
        window=graph_size(input.at("window"));
        if (!*window) fail("tensor-input","trainingBatch window must be positive");
    }
    std::vector<std::vector<std::int64_t>> owners;owners.reserve(sequences.size());
    std::size_t time=0,raw=0;
    for (const auto& row:sequences) {
        if (!row.is_array() || row.size()>max_elements)
            fail("tensor-input","trainingBatch sequences must be bounded token arrays");
        if (row.size()>max_total_elements-total-raw)
            fail("tensor-input","graph input budget exceeded");
        raw+=row.size();
        std::vector<std::int64_t> tokens;tokens.reserve(row.size());
        for (const auto& token:row) {
            const auto id=graph_size(token);
            if (id>=opts.vocab_size) fail("tensor-input","trainingBatch token is outside vocabulary");
            tokens.push_back(static_cast<std::int64_t>(id));
        }
        if (!tokens.empty()) time=std::max(time,tokens.size()-1);
        owners.push_back(std::move(tokens));
    }
    if (time && sequences.size()>max_elements/time)
        fail("tensor-input","trainingBatch padded extent exceeds element limit");
    const auto padded=sequences.size()*time;
    if (attention && time && padded>max_elements/time)
        fail("tensor-input","trainingBatch attention mask exceeds element limit");
    const auto metadata=2*padded+sequences.size();
    if (metadata>max_total_elements-total-raw)
        fail("tensor-input","graph input budget exceeded");
    total+=raw+metadata;
    opts.max_bytes=(max_total_elements*sizeof(std::int64_t));
    std::vector<std::span<const std::int64_t>> views;views.reserve(owners.size());
    for (const auto& row:owners) views.emplace_back(row);
    try {return GraphTrainingBatch{t::make_training_batch(views,opts),window};}
    catch (const std::invalid_argument&) {fail("tensor-input","Invalid trainingBatch metadata");}
    catch (const std::length_error&) {fail("tensor-input","trainingBatch exceeds byte limit");}
    catch (const std::runtime_error&) {fail("tensor-graph","Unable to construct trainingBatch");}
}

std::int64_t graph_index(const Json& value) {
    if (!value.is_number_integer())
        fail("tensor-input", "indices must contain signed 64-bit integers");
    if (value.is_number_unsigned() &&
        value.get<std::uint64_t>() > static_cast<std::uint64_t>((std::numeric_limits<std::int64_t>::max)()))
        fail("tensor-input", "indices must contain signed 64-bit integers");
    return value.get<std::int64_t>();
}

t::Shape graph_shape(const Json& value, std::string_view field) {
    if (!value.is_array() || value.size() > max_rank)
        fail("tensor-input", string(field) + " must be an array with at most eight dimensions");
    t::Shape result;
    for (const auto& extent : value) result.push_back(graph_size(extent));
    return result;
}

t::Spatial2D graph_spatial(const Json& value, std::string_view field) {
    if (!value.is_array() || value.size() != 2)
        fail("tensor-input", string(field) + " must contain [height,width]");
    const auto h = graph_size(value[0]), w = graph_size(value[1]);
    if (!h || !w) fail("tensor-input", string(field) + " dimensions must be positive");
    return {h, w};
}

t::Padding2D graph_padding(const Json& value) {
    if (!value.is_array() || value.size() != 4)
        fail("tensor-input", "padding must contain [top,bottom,left,right]");
    return {graph_size(value[0]), graph_size(value[1]), graph_size(value[2]), graph_size(value[3])};
}

float graph_number(const Json& value) {
    if (!value.is_number()) fail("tensor-input", "tensor elements must be numbers");
    const double number = value.get<double>();
    if (!std::isfinite(number) || std::abs(number) > std::numeric_limits<float>::max())
        fail("tensor-input", "tensor element is outside finite F32");
    return static_cast<float>(number);
}

void read_nested(const Json& value, std::size_t depth, t::Shape& shape,
                 std::vector<float>& data) {
    if (depth > max_rank) fail("tensor-input", "tensor rank exceeds limit");
    if (!value.is_array()) {
        if (depth != shape.size()) fail("tensor-input", "tensor must be rectangular");
        if (data.size() >= max_elements) fail("tensor-input", "tensor exceeds element limit");
        data.push_back(graph_number(value));
        return;
    }
    if (depth == max_rank || value.empty() || value.size() > max_elements)
        fail("tensor-input", "empty or oversized tensor dimension");
    if (depth == shape.size()) {
        // After the first scalar, all remaining branches must have its
        // rank. Do not grow an inferred shape to fit a later nested
        // array, which would reinterpret already collected scalars.
        if (!data.empty()) fail("tensor-input", "tensor must be rectangular");
        shape.push_back(value.size());
    } else if (shape[depth] != value.size()) fail("tensor-input", "tensor must be rectangular");
    for (const auto& child : value) read_nested(child, depth + 1, shape, data);
}

void advance_index(std::vector<std::size_t>& index, const t::Shape& shape) {
    for (std::size_t i = index.size(); i > 0; --i) {
        if (++index[i - 1] < shape[i - 1]) return;
        index[i - 1] = 0;
    }
}

std::byte graph_byte(const Json& value) {
    if (!value.is_number_integer()) fail("tensor-input", "u8 tensor elements must be integers in [0,255]");
    if (value.is_number_unsigned()) {
        const auto number = value.get<std::uint64_t>();
        if (number > 255) fail("tensor-input", "u8 tensor elements must be integers in [0,255]");
        return static_cast<std::byte>(number);
    }
    const auto number = value.get<std::int64_t>();
    if (number < 0 || number > 255) fail("tensor-input", "u8 tensor elements must be integers in [0,255]");
    return static_cast<std::byte>(number);
}

t::Tensor read_graph_tensor(const Json& node, std::size_t& total, bool cpu_backend) {
    if (!node.contains("value") && !node.contains("values"))
        fail("tensor-input", "input and constant nodes require value or values");
    if (node.contains("value") && node.contains("values"))
        fail("tensor-input", "provide only one of value and values");
    const auto& value = node.contains("value") ? node.at("value") : node.at("values");
    if (node.contains("dtype")) {
        if (!node.at("dtype").is_string()) fail("tensor-input", "graph tensor dtype must be f32 or u8");
        const auto dtype = node.at("dtype").get<string>();
        if (dtype == "u8") {
            if (!cpu_backend) fail("tensor-backend", "u8 graph tensors require the CPU backend");
            if (!node.contains("shape")) fail("tensor-input", "u8 graph tensor requires explicit shape");
            auto shape = graph_shape(node.at("shape"), "u8 shape");
            const auto elements = t::elements(shape);
            if (!elements || *elements > max_elements)
                fail("tensor-input", "invalid or oversized tensor shape");
            const auto count = *elements;
            if (count > max_total_elements - total) fail("tensor-input", "graph input budget exceeded");
            if (value.is_array()) {
                if (value.size() != count) fail("tensor-input", "flat values do not match shape");
            } else if (!shape.empty()) fail("tensor-input", "expected flat values for shape");
            total += count;
            auto tensor = take_graph_result(t::Tensor::allocate(t::DType::u8, shape));
            auto storage = tensor.view().storage;
            if (value.is_array()) {
                for (std::size_t i = 0; i < count; ++i) storage[i] = graph_byte(value[i]);
            } else storage[0] = graph_byte(value);
            return tensor;
        }
        if (dtype != "f32") fail("tensor-input", "graph tensor dtype must be f32 or u8");
    }
    t::Shape shape;
    std::vector<float> data;
    if (node.contains("shape")) {
        const auto& dims = node.at("shape");
        if (!dims.is_array() || dims.size() > max_rank) fail("tensor-input", "invalid tensor shape");
        for (const auto& dim : dims) shape.push_back(graph_size(dim));
        // The explicit shape removes ambiguity even when there are no
        // values. Use the tensor model's zero-extent count rather than
        // multiplying prefixes before discovering a zero dimension.
        const auto elements = t::elements(shape);
        if (!elements || *elements > max_elements)
            fail("tensor-input", "invalid or oversized tensor shape");
        const auto count = *elements;
        if (value.is_array()) {
            if (value.size() != count) fail("tensor-input", "flat values do not match shape");
            data.reserve(count);
            for (const auto& item : value) data.push_back(graph_number(item));
        } else {
            if (!shape.empty()) fail("tensor-input", "expected flat values for shape");
            data.push_back(graph_number(value));
        }
    } else {
        read_nested(value, 0, shape, data);
    }
    if (data.size() > max_total_elements - total) fail("tensor-input", "graph input budget exceeded");
    total += data.size();
    auto tensor = take_graph_result(t::Tensor::allocate(t::DType::f32, shape));
    std::vector<std::size_t> index(shape.size(), 0);
    for (float value_f32 : data) {
        auto stored = t::write_f32(tensor.view(), index, value_f32);
        if (!stored) fail("tensor-input", stored.error().message);
        advance_index(index, shape);
    }
    return tensor;
}

struct Operation {
    t::GraphOp op;
    std::size_t arity;
    std::size_t max_arity = 0;
    bool cpu_only = false;
};

Operation graph_operation(const string& name) {
    static const std::map<string, Operation> operations = {
        {"add", {t::GraphOp::add, 2}}, {"sub", {t::GraphOp::sub, 2}},
        {"mul", {t::GraphOp::mul, 2}}, {"div", {t::GraphOp::div, 2}},
        {"matmul", {t::GraphOp::matmul, 2}}, {"relu", {t::GraphOp::relu, 1}},
        {"sum", {t::GraphOp::sum, 1}}, {"sigmoid", {t::GraphOp::sigmoid, 1}},
        {"silu", {t::GraphOp::silu, 1}}, {"gelu", {t::GraphOp::gelu, 1}},
        {"tanh", {t::GraphOp::tanh, 1}}, {"softmax", {t::GraphOp::softmax, 1}},
        {"layer_norm", {t::GraphOp::layer_norm, 1}}, {"rms_norm", {t::GraphOp::rms_norm, 1}},
        {"layer_norm_affine", {t::GraphOp::layer_norm_affine, 3}}, {"rms_norm_affine", {t::GraphOp::rms_norm_affine, 2}},
        {"multihead_attention", {t::GraphOp::multihead_attention, 3, 4}},
        {"gru_cell", {t::GraphOp::gru_cell, 4, 6}},
        {"lstm_hidden", {t::GraphOp::lstm_hidden, 5, 7}}, {"lstm_cell_state", {t::GraphOp::lstm_cell_state, 5, 7}},
        {"conv2d", {t::GraphOp::conv2d, 2, 3}},
        {"transpose", {t::GraphOp::transpose, 1}},
        {"reshape", {t::GraphOp::reshape, 1}}, {"mean", {t::GraphOp::mean, 1}},
        {"max_pool2d", {t::GraphOp::max_pool2d, 1}}, {"average_pool2d", {t::GraphOp::average_pool2d, 1}},
        {"conv_transpose2d",{t::GraphOp::conv_transpose2d,2,3}}, {"group_norm",{t::GraphOp::group_norm,3}},
        {"batch_norm",{t::GraphOp::batch_norm,5}}, {"dropout",{t::GraphOp::dropout,1}},
        {"resize_nearest",{t::GraphOp::resize_nearest,1}}, {"resize_bilinear",{t::GraphOp::resize_bilinear,1}},
        {"log_softmax",{t::GraphOp::log_softmax,1}}, {"tensordot",{t::GraphOp::tensordot,2}},
        {"exp", {t::GraphOp::exp, 1}}, {"expm1", {t::GraphOp::expm1, 1}}, {"sqrt", {t::GraphOp::sqrt, 1}},
        {"log", {t::GraphOp::log, 1}}, {"log1p", {t::GraphOp::log1p, 1}}, {"neg", {t::GraphOp::neg, 1}}, {"abs", {t::GraphOp::abs, 1}}, {"clamp", {t::GraphOp::clamp, 1}},
        {"maximum", {t::GraphOp::maximum, 2}}, {"minimum", {t::GraphOp::minimum, 2}},
        {"reduce_max", {t::GraphOp::reduce_max, 1}}, {"reduce_min", {t::GraphOp::reduce_min, 1}},
        {"concatenate", {t::GraphOp::concatenate, 1, max_nodes}},
        {"stack", {t::GraphOp::stack, 1, max_nodes}}, {"pad", {t::GraphOp::pad, 1}},
        {"slice", {t::GraphOp::slice, 1}}, {"tile", {t::GraphOp::tile, 1}},
        {"repeat_interleave", {t::GraphOp::repeat_interleave, 1}},
        {"broadcast_to", {t::GraphOp::broadcast_to, 1}},
        {"index_select", {t::GraphOp::index_select, 1}}, {"gather", {t::GraphOp::gather, 1}},
        {"scatter_add", {t::GraphOp::scatter_add, 2}}, {"scatter_mean", {t::GraphOp::scatter_mean, 2}}, {"scatter_sum", {t::GraphOp::scatter_sum, 2}}, {"slice_assign", {t::GraphOp::slice_assign, 2}},
        {"where", {t::GraphOp::where, 3}},
        {"eq", {t::GraphOp::eq, 2, 0, true}}, {"ne", {t::GraphOp::ne, 2, 0, true}},
        {"lt", {t::GraphOp::lt, 2, 0, true}}, {"le", {t::GraphOp::le, 2, 0, true}},
        {"gt", {t::GraphOp::gt, 2, 0, true}}, {"ge", {t::GraphOp::ge, 2, 0, true}},
        {"isfinite", {t::GraphOp::isfinite, 1, 0, true}},
        {"isnan", {t::GraphOp::isnan, 1, 0, true}}, {"l2_norm", {t::GraphOp::l2_norm, 1}},
        {"cosine_similarity", {t::GraphOp::cosine_similarity, 2}}, {"dot", {t::GraphOp::dot, 2}},
        {"l2_distance", {t::GraphOp::l2_distance, 2}}, {"l1_distance", {t::GraphOp::l1_distance, 2}},
        {"sort_values", {t::GraphOp::sort_values, 1}}, {"top_k_values", {t::GraphOp::top_k_values, 1}},
        {"mean_squared_error", {t::GraphOp::mean_squared_error, 2}}, {"mean_huber_loss", {t::GraphOp::mean_huber_loss, 2}},
        {"mean_bce_with_logits", {t::GraphOp::mean_bce_with_logits, 2}}, {"mean_absolute_error", {t::GraphOp::mean_absolute_error, 2}},
        {"masked_mean_squared_error", {t::GraphOp::masked_mean_squared_error, 3}}, {"masked_huber_loss", {t::GraphOp::masked_huber_loss, 3}},
        {"pixel_shuffle", {t::GraphOp::pixel_shuffle, 1}}, {"pixel_unshuffle", {t::GraphOp::pixel_unshuffle, 1}}, {"rope", {t::GraphOp::rope, 1}},
        {"label_smoothed_cross_entropy", {t::GraphOp::label_smoothed_cross_entropy, 1}},
        {"masked_sequence_cross_entropy", {t::GraphOp::masked_sequence_cross_entropy, 2}},
        {"negative_log_likelihood", {t::GraphOp::negative_log_likelihood, 1}}, {"cross_entropy", {t::GraphOp::cross_entropy, 1}},
        {"average_adaptive_pool2d", {t::GraphOp::average_adaptive_pool2d, 1}}, {"max_adaptive_pool2d", {t::GraphOp::max_adaptive_pool2d, 1}},
        {"embedding", {t::GraphOp::embedding, 1}}
    };
    const auto found = operations.find(name);
    if (found == operations.end()) fail("tensor-input", "unknown graph operation: " + name);
    return found->second;
}

std::size_t graph_output_count(const t::Shape& shape) {
    const auto count = take_graph_result(t::elements(shape));
    if (count > max_elements) fail("tensor-graph", "output exceeds element limit");
    return count;
}

Json graph_tensor_json(const t::Tensor& tensor) {
    const auto& shape = tensor.shape();
    const auto count = graph_output_count(shape);
    Json values = Json::array();
    std::vector<std::size_t> index(shape.size(), 0);
    for (std::size_t i = 0; i < count; ++i) {
        if (tensor.dtype() == t::DType::u8) {
            const auto view = tensor.view();
            const auto offset = take_graph_result(t::locate(view.layout, index, view.storage.size()));
            values.push_back(std::to_integer<unsigned>(view.storage[offset]));
        } else {
            const auto value = take_graph_result(t::read_f32(tensor.view(), index));
            values.push_back(std::isfinite(value) ? Json(value) : Json(nullptr));
        }
        advance_index(index, shape);
    }
    return {{"dtype", tensor.dtype() == t::DType::u8 ? "u8" : "f32"}, {"shape", shape}, {"values", std::move(values)}};
}
} // namespace

Json tensor_graph_request(const Options& options, const Json& request) {
    if (options.tensor_backend != "cpu" && options.tensor_backend != "cuda" && options.tensor_backend != "ggml")
        fail("tensor-backend", "graph requires cpu, cuda or ggml backend");
#if !defined(CX_WITH_TENSOR_CUDA)
    if (options.tensor_backend == "cuda") fail("tensor-backend", "CUDA graph support is not built");
#endif
    if (!request.is_object() || !request.contains("nodes") || !request.contains("outputs"))
        fail("tensor-input", "graph requires nodes and outputs");
    const auto& nodes = request.at("nodes");
    const auto& outputs = request.at("outputs");
    if (!nodes.is_array() || nodes.empty() || nodes.size() > max_nodes ||
        !outputs.is_array() || outputs.empty() || outputs.size() > max_nodes)
        fail("tensor-input", "invalid graph node or output count");

    t::Graph graph(max_nodes);
    std::map<string, t::NodeId> ids;
    std::vector<t::Tensor> owners;
    std::vector<t::NodeId> input_ids;
    owners.reserve(nodes.size());
    std::size_t total = 0, generated_elements = 0;
    for (const auto& node : nodes) {
        if (!node.is_object() || !node.contains("id")) fail("tensor-input", "node requires id");
        const auto name = graph_name(node.at("id"));
        if (ids.contains(name)) fail("tensor-input", "duplicate graph ID: " + name);
        string kind;
        if (node.contains("op")) {
            if (!node.at("op").is_string()) fail("tensor-input", "node op must be a string");
            kind = node.at("op").get<string>();
            if (node.contains("type")) {
                if (!node.at("type").is_string()) fail("tensor-input", "node type must be a string");
                if (node.at("type") != kind)
                    fail("tensor-input", "conflicting graph node op and type");
            }
        } else if (node.contains("type")) {
            if (!node.at("type").is_string()) fail("tensor-input", "node type must be a string");
            kind = node.at("type").get<string>();
        } else fail("tensor-input", "node requires op or type");
        t::NodeId id;
        if (kind == "input" || kind == "constant") {
            auto tensor = read_graph_tensor(node, total, options.tensor_backend == "cpu");
            if (kind == "constant") id = take_graph_result(graph.constant(std::move(tensor)));
            else {
                id = take_graph_result(graph.input(tensor.dtype(), tensor.shape()));
                input_ids.push_back(id);
                owners.push_back(std::move(tensor));
            }
        } else if (kind == "training_batch_embedding" || kind == "training_batch_cross_entropy") {
            if (options.tensor_backend!="cpu")
                fail("tensor-backend",kind+" graph operation requires the CPU backend");
            if (!node.contains("inputs") || !node.at("inputs").is_array() || node.at("inputs").size()!=1)
                fail("tensor-input","incorrect graph operation input count");
            if (!node.contains("trainingBatch")) fail("tensor-input",kind+" requires trainingBatch");
            for (const auto* key:{"axis","keepDims","epsilon","smoothing","paddingIdx","indices","indicesShape"})
                if (node.contains(key))
                    fail("tensor-input",kind+" uses owning TrainingBatch metadata without axis, keepDims, epsilon, smoothing, paddingIdx or explicit indices");
            const auto ref=graph_name(node.at("inputs")[0]);
            const auto found=ids.find(ref);
            if (found==ids.end()) fail("tensor-input","unknown or forward graph reference: "+ref);
            t::CrossEntropyOptions loss;
            if (kind=="training_batch_cross_entropy") {
                if (node.contains("ignoredId")) loss.ignored_id=graph_size(node.at("ignoredId"));
                if (node.contains("emptyPolicy")) {
                    const auto& policy=node.at("emptyPolicy");
                    if (!policy.is_string() || (policy!="error" && policy!="zero"))
                        fail("tensor-input","emptyPolicy must be error or zero");
                    if (policy=="zero") loss.empty_policy=t::EmptyLossPolicy::zero;
                }
            } else if (node.contains("ignoredId") || node.contains("emptyPolicy"))
                fail("tensor-input","training_batch_embedding does not accept ignoredId or emptyPolicy");
            auto batch=read_training_batch(node,total,false);
            const auto before=graph.nodes().size();
            id=take_graph_result(kind=="training_batch_embedding"
                ? graph.training_batch_embedding(found->second,batch->batch)
                : graph.training_batch_cross_entropy(found->second,batch->batch,loss));
            for (auto i=before;i<graph.nodes().size();++i) {
                const auto count=graph_output_count(graph.nodes()[i].shape);
                if (count>max_total_elements-generated_elements)
                    fail("tensor-graph","TrainingBatch generated element budget exceeded");
                generated_elements+=count;
            }
        } else if (kind == "gated_transformer_block") {
            if (options.tensor_backend != "cpu")
                fail("tensor-backend", "gated_transformer_block graph operation requires the CPU backend");
            if (!node.contains("inputs") || !node.at("inputs").is_array() ||
                node.at("inputs").size()<10 || node.at("inputs").size()>11)
                fail("tensor-input", "incorrect graph operation input count");
            for (const auto* key:{"axis","keepDims","causalOffset"})
                if (node.contains(key))
                    fail("tensor-input","gated_transformer_block uses learned RMS pre-norm QKV without axis, keepDims or causalOffset");
            t::GraphGatedTransformerOptions params;
            params.rotary=transformer_rotary_options(node);
            if (!node.contains("queryHeads") || !node.contains("kvHeads") || !node.contains("depth"))
                fail("tensor-input","gated_transformer_block requires queryHeads, kvHeads and depth");
            params.query_heads=graph_size(node.at("queryHeads"));params.kv_heads=graph_size(node.at("kvHeads"));params.depth=graph_size(node.at("depth"));
            if (node.contains("epsilon")) {
                params.epsilon=graph_number(node.at("epsilon"));
                if (params.epsilon<=0) fail("tensor-input","epsilon must be positive");
            }
            if (node.contains("causal")) {
                if (!node.at("causal").is_boolean()) fail("tensor-input","causal must be a boolean");
                params.causal=node.at("causal").get<bool>();
            }
            if (node.contains("activation")) {
                if (!node.at("activation").is_string())
                    fail("tensor-input","gated_transformer_block activation must be a string");
                const auto mode=node.at("activation").get<string>();
                if (mode=="geglu") params.activation=t::GatedFeedForwardOp::geglu;
                else if (mode!="swiglu") fail("tensor-input","gated_transformer_block activation must be swiglu or geglu");
            }
            std::vector<t::NodeId> inputs;
            for (const auto& input:node.at("inputs")) {
                const auto ref=graph_name(input);const auto found=ids.find(ref);
                if (found==ids.end()) fail("tensor-input","unknown or forward graph reference: "+ref);
                inputs.push_back(found->second);
            }
            if (inputs.size()==11) params.additive_mask=inputs[10];
            if (node.contains("trainingBatch") && params.additive_mask)
                fail("tensor-input","trainingBatch cannot be combined with explicit additive mask");
            auto batch=read_training_batch(node,total,true);
            const t::GraphGatedTransformerWeights weights{{inputs[1],inputs[2],inputs[3],inputs[4]},
                inputs[5],inputs[6],inputs[7],inputs[8],inputs[9]};
            const auto before=graph.nodes().size();
            id=take_graph_result(batch
                ? graph.training_batch_gated_transformer_block(inputs[0],weights,batch->batch,params,batch->window,max_elements*sizeof(float))
                : graph.gated_transformer_block(inputs[0],weights,params));
            for (auto i=before;i<graph.nodes().size();++i) {
                const auto count=graph_output_count(graph.nodes()[i].shape);
                if (count>max_total_elements-generated_elements)
                    fail("tensor-graph","Gated Transformer block generated element budget exceeded");
                generated_elements+=count;
            }
        } else if (kind == "transformer_block") {
            if (options.tensor_backend != "cpu")
                fail("tensor-backend", "transformer_block graph operation requires the CPU backend");
            if (!node.contains("inputs") || !node.at("inputs").is_array() ||
                node.at("inputs").size()<5 || node.at("inputs").size()>8)
                fail("tensor-input", "incorrect graph operation input count");
            for (const auto* key:{"axis","keepDims","causalOffset"})
                if (node.contains(key))
                    fail("tensor-input", "transformer_block uses RMS pre-norm QKV without axis, keepDims or causalOffset");
            t::GraphTransformerBlockOptions params;
            params.rotary=transformer_rotary_options(node);
            if (!node.contains("queryHeads") || !node.contains("kvHeads") || !node.contains("depth"))
                fail("tensor-input", "transformer_block requires queryHeads, kvHeads and depth");
            params.query_heads=graph_size(node.at("queryHeads"));
            params.kv_heads=graph_size(node.at("kvHeads"));
            params.depth=graph_size(node.at("depth"));
            if (node.contains("epsilon")) {
                params.epsilon=graph_number(node.at("epsilon"));
                if (params.epsilon<=0) fail("tensor-input", "epsilon must be positive");
            }
            if (node.contains("causal")) {
                if (!node.at("causal").is_boolean()) fail("tensor-input","causal must be a boolean");
                params.causal=node.at("causal").get<bool>();
            }
            const auto n=node.at("inputs").size();
            const bool ff=n>=7, mask=n==6 || n==8;
            auto activation=t::ActivationOp::gelu;
            if (node.contains("activation")) {
                if (!ff) fail("tensor-input","transformer_block activation requires feed-forward weights");
                if (!node.at("activation").is_string())
                    fail("tensor-input","transformer_block activation must be a string");
                const auto mode=node.at("activation").get<string>();
                if (mode=="sigmoid") activation=t::ActivationOp::sigmoid;
                else if (mode=="silu") activation=t::ActivationOp::silu;
                else if (mode=="tanh") activation=t::ActivationOp::tanh;
                else if (mode!="gelu")
                    fail("tensor-input","transformer_block activation must be sigmoid, silu, gelu or tanh");
            }
            std::vector<t::NodeId> inputs;
            for (const auto& input:node.at("inputs")) {
                const auto ref=graph_name(input);
                const auto found=ids.find(ref);
                if (found==ids.end()) fail("tensor-input","unknown or forward graph reference: "+ref);
                inputs.push_back(found->second);
            }
            if (ff) params.feed_forward=t::GraphTransformerFeedForward{inputs[5],inputs[6],activation};
            if (mask) params.additive_mask=inputs.back();
            const auto before=graph.nodes().size();
            if (node.contains("trainingBatch") && params.additive_mask)
                fail("tensor-input","trainingBatch cannot be combined with explicit additive mask");
            auto batch=read_training_batch(node,total,true);
            const t::GraphTransformerAttentionWeights weights{inputs[1],inputs[2],inputs[3],inputs[4]};
            id=take_graph_result(batch
                ? graph.training_batch_transformer_block(inputs[0],weights,batch->batch,params,batch->window,max_elements*sizeof(float))
                : graph.transformer_block(inputs[0],weights,params));
            for (auto i=before;i<graph.nodes().size();++i) {
                const auto count=graph_output_count(graph.nodes()[i].shape);
                if (count>max_total_elements-generated_elements)
                    fail("tensor-graph","Transformer block generated element budget exceeded");
                generated_elements+=count;
            }
        } else if (kind == "split_attention_heads" || kind == "merge_attention_heads") {
            if (options.tensor_backend != "cpu")
                fail("tensor-backend", kind + " graph operation requires the CPU backend");
            if (!node.contains("inputs") || !node.at("inputs").is_array() || node.at("inputs").size()!=1)
                fail("tensor-input", "incorrect graph operation input count");
            for (const auto* key:{"axis","keepDims","epsilon"})
                if (node.contains(key))
                    fail("tensor-input",kind + " uses transformer projection layout without axis, keepDims or epsilon");
            std::size_t heads=0;
            if (kind=="split_attention_heads") {
                if (!node.contains("heads")) fail("tensor-input","split_attention_heads requires heads");
                heads=graph_size(node.at("heads"));
                if (!heads) fail("tensor-input","heads must be positive");
            } else if (node.contains("heads"))
                fail("tensor-input","merge_attention_heads infers heads from input shape");
            const auto ref=graph_name(node.at("inputs")[0]);
            const auto found=ids.find(ref);
            if (found==ids.end()) fail("tensor-input","unknown or forward graph reference: "+ref);
            const auto before=graph.nodes().size();
            id=take_graph_result(kind=="split_attention_heads"
                ? graph.split_attention_heads(found->second,heads)
                : graph.merge_attention_heads(found->second));
            for (auto i=before;i<graph.nodes().size();++i) {
                const auto count=graph_output_count(graph.nodes()[i].shape);
                if (count>max_total_elements-generated_elements)
                    fail("tensor-graph","attention head layout generated element budget exceeded");
                generated_elements+=count;
            }
        } else if (kind == "multihead_rope") {
            if (options.tensor_backend != "cpu")
                fail("tensor-backend", "multihead_rope graph operation requires the CPU backend");
            if (!node.contains("inputs") || !node.at("inputs").is_array() || node.at("inputs").size()!=1)
                fail("tensor-input", "incorrect graph operation input count");
            if (!node.contains("rotaryDimension"))
                fail("tensor-input", "multihead_rope requires rotaryDimension");
            const auto dimension=graph_size(node.at("rotaryDimension"));
            const auto offset=node.contains("positionOffset") ? graph_size(node.at("positionOffset")) : 0;
            double theta=10000.0;
            if (node.contains("theta")) {
                const auto& value=node.at("theta");
                if (!value.is_number()) fail("tensor-input", "multihead_rope theta must be a finite positive number");
                theta=value.get<double>();
                if (!std::isfinite(theta) || theta<=0)
                    fail("tensor-input", "multihead_rope theta must be a finite positive number");
            }
            for (const auto* key : {"axis", "keepDims", "epsilon"})
                if (node.contains(key))
                    fail("tensor-input", "multihead_rope uses the final feature and sequence dimensions without axis, keepDims or epsilon");
            const auto ref=graph_name(node.at("inputs")[0]);
            const auto found=ids.find(ref);
            if (found==ids.end()) fail("tensor-input","unknown or forward graph reference: "+ref);
            const auto before=graph.nodes().size();
            id=take_graph_result(graph.multihead_rope(found->second,dimension,offset,theta));
            for (auto i=before;i<graph.nodes().size();++i) {
                const auto count=graph_output_count(graph.nodes()[i].shape);
                if (count>max_total_elements-generated_elements)
                    fail("tensor-graph","multihead RoPE generated element budget exceeded");
                generated_elements+=count;
            }
        } else if (kind == "scaled_dot_product_attention") {
            if (options.tensor_backend != "cpu")
                fail("tensor-backend", "scaled_dot_product_attention graph operation requires the CPU backend");
            if (!node.contains("inputs") || !node.at("inputs").is_array() ||
                node.at("inputs").size() < 3 || node.at("inputs").size() > 4)
                fail("tensor-input", "incorrect graph operation input count");
            for (const auto* key : {"axis", "keepDims", "epsilon"})
                if (node.contains(key))
                    fail("tensor-input", "scaled_dot_product_attention uses rank-two or rank-three QKV without axis, keepDims or epsilon");
            bool causal = false;
            if (node.contains("causal")) {
                if (!node.at("causal").is_boolean()) fail("tensor-input", "causal must be a boolean");
                causal = node.at("causal").get<bool>();
            }
            const auto offset = node.contains("causalOffset") ? graph_size(node.at("causalOffset")) : 0;
            std::vector<t::NodeId> inputs;
            for (const auto& input : node.at("inputs")) {
                const auto ref = graph_name(input);
                const auto found = ids.find(ref);
                if (found == ids.end()) fail("tensor-input", "unknown or forward graph reference: " + ref);
                inputs.push_back(found->second);
            }
            std::optional<t::NodeId> mask;
            if (inputs.size() == 4) mask = inputs[3];
            const auto before = graph.nodes().size();
            id = take_graph_result(graph.scaled_dot_product_attention(inputs[0], inputs[1], inputs[2], mask, causal, offset));
            for (auto i = before; i < graph.nodes().size(); ++i) {
                const auto count = graph_output_count(graph.nodes()[i].shape);
                if (count > max_total_elements - generated_elements)
                    fail("tensor-graph", "single-head attention generated element budget exceeded");
                generated_elements += count;
            }
        } else if (kind == "gated_feed_forward") {
            if (options.tensor_backend != "cpu")
                fail("tensor-backend", "gated_feed_forward graph operation requires the CPU backend");
            if (!node.contains("inputs") || !node.at("inputs").is_array() || node.at("inputs").size() != 4)
                fail("tensor-input", "incorrect graph operation input count");
            for (const auto* key : {"axis", "keepDims", "epsilon"})
                if (node.contains(key))
                    fail("tensor-input", "gated_feed_forward uses final hidden dimension without axis, keepDims or epsilon");
            auto activation = t::GatedFeedForwardOp::swiglu;
            if (node.contains("activation")) {
                if (!node.at("activation").is_string())
                    fail("tensor-input", "gated_feed_forward activation must be a string");
                const auto mode = node.at("activation").get<string>();
                if (mode == "geglu") activation = t::GatedFeedForwardOp::geglu;
                else if (mode != "swiglu")
                    fail("tensor-input", "gated_feed_forward activation must be swiglu or geglu");
            }
            std::vector<t::NodeId> inputs;
            for (const auto& input : node.at("inputs")) {
                const auto ref = graph_name(input);
                const auto found = ids.find(ref);
                if (found == ids.end()) fail("tensor-input", "unknown or forward graph reference: " + ref);
                inputs.push_back(found->second);
            }
            const auto before = graph.nodes().size();
            id = take_graph_result(graph.gated_feed_forward(inputs[0], inputs[1], inputs[2], inputs[3], activation));
            // Expanded intermediate shapes consume the existing bounded node
            // capacity and a cumulative element budget before execution.
            for (auto i = before; i < graph.nodes().size(); ++i) {
                const auto count = graph_output_count(graph.nodes()[i].shape);
                if (count > max_total_elements - generated_elements)
                    fail("tensor-graph", "gated feed-forward generated element budget exceeded");
                generated_elements += count;
            }
        } else {
            const auto op = graph_operation(kind);
            if (op.cpu_only && options.tensor_backend != "cpu")
                fail("tensor-backend", "u8 graph tensors require the CPU backend");
            if ((op.op == t::GraphOp::l2_norm || op.op == t::GraphOp::cosine_similarity ||
                 op.op == t::GraphOp::dot || op.op == t::GraphOp::l2_distance ||
                 op.op == t::GraphOp::l1_distance || op.op == t::GraphOp::sort_values ||
                 op.op == t::GraphOp::top_k_values || op.op == t::GraphOp::mean_squared_error ||
                 op.op == t::GraphOp::mean_huber_loss || op.op == t::GraphOp::mean_bce_with_logits ||
                 op.op == t::GraphOp::mean_absolute_error || op.op == t::GraphOp::masked_mean_squared_error ||
                 op.op == t::GraphOp::masked_huber_loss || op.op == t::GraphOp::pixel_shuffle ||
                 op.op == t::GraphOp::pixel_unshuffle || op.op == t::GraphOp::scatter_mean || op.op == t::GraphOp::scatter_sum || op.op == t::GraphOp::rope ||
                 op.op == t::GraphOp::label_smoothed_cross_entropy || op.op == t::GraphOp::masked_sequence_cross_entropy || op.op == t::GraphOp::negative_log_likelihood || op.op == t::GraphOp::cross_entropy ||
                 op.op == t::GraphOp::average_adaptive_pool2d || op.op == t::GraphOp::max_adaptive_pool2d ||
                 op.op == t::GraphOp::embedding || op.op == t::GraphOp::abs || op.op == t::GraphOp::clamp ||
                 op.op == t::GraphOp::log1p || op.op == t::GraphOp::expm1 || op.op == t::GraphOp::gru_cell ||
                 op.op == t::GraphOp::lstm_hidden || op.op == t::GraphOp::lstm_cell_state ||
                 op.op == t::GraphOp::layer_norm_affine || op.op == t::GraphOp::rms_norm_affine) && options.tensor_backend != "cpu")
                fail("tensor-backend", kind + " graph operation requires the CPU backend");
            const auto max_arity = op.max_arity ? op.max_arity : op.arity;
            if (!node.contains("inputs") || !node.at("inputs").is_array() ||
                node.at("inputs").size() < op.arity || node.at("inputs").size() > max_arity)
                fail("tensor-input", "incorrect graph operation input count");
            std::vector<t::NodeId> inputs;
            for (const auto& input : node.at("inputs")) {
                const auto ref = graph_name(input);
                const auto found = ids.find(ref);
                if (found == ids.end()) fail("tensor-input", "unknown or forward graph reference: " + ref);
                inputs.push_back(found->second);
            }
            t::GraphParameters params;
            if (op.op == t::GraphOp::lstm_hidden || op.op == t::GraphOp::lstm_cell_state) {
                if (node.contains("recurrentBiasOnly")) {
                    if (!node.at("recurrentBiasOnly").is_boolean())
                        fail("tensor-input", "recurrentBiasOnly must be a boolean");
                    params.lstm_recurrent_bias_only = node.at("recurrentBiasOnly").get<bool>();
                    if (params.lstm_recurrent_bias_only && inputs.size() != 6)
                        fail("tensor-input", "LSTM recurrent bias only requires six inputs");
                }
                if (node.contains("axis") || node.contains("keepDims") || node.contains("epsilon"))
                    fail("tensor-input", kind + " uses [batch,feature] operands without axis, keepDims or epsilon");
            }
            if (op.op == t::GraphOp::cross_entropy) {
                if (!node.contains("labels") || !node.at("labels").is_array() || node.at("labels").size() > max_elements)
                    fail("tensor-input", "cross entropy labels must be a bounded array");
                const auto& labels = node.at("labels");
                if (labels.size() > max_total_elements - total)
                    fail("tensor-input", "graph input budget exceeded");
                total += labels.size();
                params.cross_entropy_labels.reserve(labels.size());
                for (const auto& label : labels) params.cross_entropy_labels.push_back(graph_size(label));
                if (node.contains("ignoredId")) params.ignored_class_id = graph_size(node.at("ignoredId"));
                if (node.contains("emptyPolicy")) {
                    const auto& policy = node.at("emptyPolicy");
                    if (!policy.is_string() || (policy != "error" && policy != "zero"))
                        fail("tensor-input", "emptyPolicy must be error or zero");
                    params.class_empty_zero = policy == "zero";
                }
                if (node.contains("axis") || node.contains("keepDims") || node.contains("epsilon") || node.contains("smoothing"))
                    fail("tensor-input", "cross_entropy uses rank-two logits without axis, keepDims, epsilon or smoothing");
            }
            if (op.op == t::GraphOp::negative_log_likelihood) {
                if (!node.contains("labels") || !node.at("labels").is_array() || node.at("labels").size() > max_elements)
                    fail("tensor-input", "NLL labels must be a bounded array");
                const auto& labels = node.at("labels");
                if (labels.size() > max_total_elements - total)
                    fail("tensor-input", "graph input budget exceeded");
                total += labels.size();
                params.nll_labels.reserve(labels.size());
                for (const auto& label : labels) params.nll_labels.push_back(graph_size(label));
                if (node.contains("ignoredId")) params.ignored_class_id = graph_size(node.at("ignoredId"));
                if (node.contains("emptyPolicy")) {
                    const auto& policy = node.at("emptyPolicy");
                    if (!policy.is_string() || (policy != "error" && policy != "zero"))
                        fail("tensor-input", "emptyPolicy must be error or zero");
                    params.class_empty_zero = policy == "zero";
                }
                if (node.contains("axis") || node.contains("keepDims") || node.contains("epsilon") || node.contains("smoothing"))
                    fail("tensor-input", "negative_log_likelihood uses rank-two log probabilities without axis, keepDims, epsilon or smoothing");
            }
            if (op.op == t::GraphOp::masked_sequence_cross_entropy) {
                if (!node.contains("labels") || !node.at("labels").is_array() || node.at("labels").size() > max_elements)
                    fail("tensor-input", "sequence labels must be a bounded array");
                const auto& labels = node.at("labels");
                if (labels.size() > max_total_elements - total)
                    fail("tensor-input", "graph input budget exceeded");
                total += labels.size();
                params.sequence_labels.reserve(labels.size());
                for (const auto& label : labels) params.sequence_labels.push_back(graph_size(label));
                if (node.contains("ignoredId")) params.ignored_class_id = graph_size(node.at("ignoredId"));
                if (node.contains("emptyPolicy")) {
                    const auto& policy = node.at("emptyPolicy");
                    if (!policy.is_string() || (policy != "error" && policy != "zero"))
                        fail("tensor-input", "emptyPolicy must be error or zero");
                    params.class_empty_zero = policy == "zero";
                }
                if (node.contains("axis") || node.contains("keepDims") || node.contains("epsilon") || node.contains("smoothing"))
                    fail("tensor-input", "masked_sequence_cross_entropy uses the final class dimension without axis, keepDims, epsilon or smoothing");
            }
            if (op.op == t::GraphOp::gru_cell) {
                if (node.contains("recurrentBiasOnly")) {
                    if (!node.at("recurrentBiasOnly").is_boolean())
                        fail("tensor-input", "recurrentBiasOnly must be a boolean");
                    params.gru_recurrent_bias_only = node.at("recurrentBiasOnly").get<bool>();
                    if (params.gru_recurrent_bias_only && inputs.size() != 5)
                        fail("tensor-input", "GRU recurrent bias only requires five inputs");
                }
                if (node.contains("axis") || node.contains("keepDims") || node.contains("epsilon"))
                    fail("tensor-input", "gru_cell uses [batch,feature] operands without axis, keepDims or epsilon");
            }
            if ((op.op == t::GraphOp::log1p || op.op == t::GraphOp::expm1) &&
                (node.contains("axis") || node.contains("keepDims") || node.contains("epsilon")))
                fail("tensor-input", kind + " is elementwise without axis, keepDims or epsilon");
            if (op.op == t::GraphOp::clamp) {
                if (!node.contains("min") || !node.contains("max"))
                    fail("tensor-input", "clamp requires min and max");
                params.clamp_min = graph_number(node.at("min"));
                params.clamp_max = graph_number(node.at("max"));
                if (node.at("min").get<double>() > node.at("max").get<double>())
                    fail("tensor-input", "clamp min must not exceed max");
                if (node.contains("axis") || node.contains("keepDims") || node.contains("epsilon"))
                    fail("tensor-input", "clamp is elementwise without axis, keepDims or epsilon");
            }
            if (op.op == t::GraphOp::abs &&
                (node.contains("axis") || node.contains("keepDims") || node.contains("epsilon")))
                fail("tensor-input", "abs is elementwise without axis, keepDims or epsilon");
            if (op.op == t::GraphOp::embedding) {
                if (!node.contains("indices") || !node.contains("indicesShape"))
                    fail("tensor-input", "embedding requires indices and indicesShape");
                const auto& indices = node.at("indices");
                if (!indices.is_array() || indices.size() > max_elements)
                    fail("tensor-input", "indices must be a bounded array");
                if (indices.size() > max_total_elements - total)
                    fail("tensor-input", "graph input budget exceeded");
                total += indices.size();
                params.selected_indices.reserve(indices.size());
                for (const auto& index : indices) params.selected_indices.push_back(graph_index(index));
                params.embedding_indices_shape = graph_shape(node.at("indicesShape"), "indicesShape");
                if (node.contains("paddingIdx"))
                    params.embedding_padding_idx = graph_index(node.at("paddingIdx"));
                if (node.contains("axis") || node.contains("keepDims") || node.contains("epsilon"))
                    fail("tensor-input", "embedding uses table rows without axis, keepDims or epsilon");
            }
            if (op.op == t::GraphOp::average_adaptive_pool2d || op.op == t::GraphOp::max_adaptive_pool2d) {
                if (!node.contains("size")) fail("tensor-input", kind + " requires size [height,width]");
                const auto size = graph_spatial(node.at("size"), "adaptive pool size");
                params.adaptive_output_height = size.h;
                params.adaptive_output_width = size.w;
                for (const auto* key : {"axis", "keepDims", "epsilon", "kernel", "stride", "padding", "coordinateMode", "countIncludePad"})
                    if (node.contains(key)) fail("tensor-input", kind + " uses explicit NCHW output size without " + string(key));
            }
            if (op.op == t::GraphOp::label_smoothed_cross_entropy) {
                if (!node.contains("targets") || !node.at("targets").is_array() || node.at("targets").size() > max_elements)
                    fail("tensor-input", "cross entropy targets must be a bounded array");
                const auto& targets = node.at("targets");
                if (targets.size() > max_total_elements - total)
                    fail("tensor-input", "graph input budget exceeded");
                total += targets.size();
                params.class_targets.reserve(targets.size());
                for (const auto& target : targets) {
                    if (target.is_null()) params.class_targets.emplace_back(std::nullopt);
                    else params.class_targets.emplace_back(graph_size(target));
                }
                if (node.contains("ignoredId")) params.ignored_class_id = graph_size(node.at("ignoredId"));
                if (node.contains("smoothing")) {
                    const auto& smoothing = node.at("smoothing");
                    if (!smoothing.is_number()) fail("tensor-input", "smoothing must be a number in [0,1]");
                    const double value = smoothing.get<double>();
                    if (!std::isfinite(value) || value < 0 || value > 1)
                        fail("tensor-input", "smoothing must be a number in [0,1]");
                    params.label_smoothing = static_cast<float>(value);
                }
                if (node.contains("emptyPolicy")) {
                    const auto& policy = node.at("emptyPolicy");
                    if (!policy.is_string() || (policy != "error" && policy != "zero"))
                        fail("tensor-input", "emptyPolicy must be error or zero");
                    params.class_empty_zero = policy == "zero";
                }
                if (node.contains("keepDims") || node.contains("epsilon"))
                    fail("tensor-input", "label_smoothed_cross_entropy returns scalar loss without keepDims or epsilon");
            }
            if (op.op == t::GraphOp::rope) {
                if (!node.contains("rotaryDimension")) fail("tensor-input", "rope requires rotaryDimension");
                params.rotary_dimension = graph_size(node.at("rotaryDimension"));
                if (node.contains("positionOffset"))
                    params.rotary_position_offset = graph_size(node.at("positionOffset"));
                if (node.contains("theta")) {
                    const auto& theta = node.at("theta");
                    if (!theta.is_number()) fail("tensor-input", "rope theta must be a finite positive number");
                    params.rotary_theta = theta.get<double>();
                    if (!std::isfinite(params.rotary_theta) || params.rotary_theta <= 0)
                        fail("tensor-input", "rope theta must be a finite positive number");
                }
                if (node.contains("axis") || node.contains("keepDims") || node.contains("epsilon"))
                    fail("tensor-input", "rope uses the final feature and sequence dimensions without axis, keepDims or epsilon");
            }
            if (op.op == t::GraphOp::scatter_mean || op.op == t::GraphOp::scatter_sum) {
                if (node.contains("includeBase")) {
                    if (!node.at("includeBase").is_boolean()) fail("tensor-input", "includeBase must be a boolean");
                    params.scatter_include_base = node.at("includeBase").get<bool>();
                }
                if (node.contains("keepDims") || node.contains("epsilon"))
                    fail("tensor-input", kind + " preserves base shape without keepDims or epsilon");
            }
            if (op.op == t::GraphOp::pixel_shuffle || op.op == t::GraphOp::pixel_unshuffle) {
                if (!node.contains("scale")) fail("tensor-input", kind + " requires scale");
                params.pixel_scale = graph_size(node.at("scale"));
                if (!params.pixel_scale) fail("tensor-input", "pixel scale must be positive");
                if (node.contains("axis") || node.contains("keepDims") || node.contains("epsilon"))
                    fail("tensor-input", kind + " uses NCHW layout without axis, keepDims or epsilon");
            }
            if ((op.op == t::GraphOp::layer_norm_affine || op.op == t::GraphOp::rms_norm_affine) && node.contains("keepDims"))
                fail("tensor-input", kind + " preserves input shape without keepDims");
            if (node.contains("axis") && !node.at("axis").is_null())
                params.axis = graph_size(node.at("axis"));
            if (op.op == t::GraphOp::sort_values) {
                if (node.contains("descending")) {
                    if (!node.at("descending").is_boolean()) fail("tensor-input", "descending must be a boolean");
                    params.sort_descending = node.at("descending").get<bool>();
                }
                if (node.contains("keepDims")) fail("tensor-input", "sort_values does not accept keepDims");
            }
            if (op.op == t::GraphOp::top_k_values) {
                if (!node.contains("count")) fail("tensor-input", "top_k_values requires count");
                params.top_k_count = graph_size(node.at("count"));
                if (node.contains("smallest")) {
                    if (!node.at("smallest").is_boolean()) fail("tensor-input", "smallest must be a boolean");
                    params.top_k_smallest = node.at("smallest").get<bool>();
                }
                if (node.contains("keepDims")) fail("tensor-input", "top_k_values does not accept keepDims");
                if (node.contains("descending")) fail("tensor-input", "top_k_values uses smallest, not descending");
            }
            if ((op.op == t::GraphOp::mean_squared_error || op.op == t::GraphOp::mean_huber_loss ||
                 op.op == t::GraphOp::mean_bce_with_logits || op.op == t::GraphOp::mean_absolute_error ||
                 op.op == t::GraphOp::masked_mean_squared_error || op.op == t::GraphOp::masked_huber_loss) &&
                (node.contains("axis") || node.contains("keepDims") || node.contains("epsilon")))
                fail("tensor-input", kind + " always reduces all elements without axis, keepDims or epsilon");
            if ((op.op == t::GraphOp::mean_bce_with_logits || op.op == t::GraphOp::mean_absolute_error ||
                 op.op == t::GraphOp::masked_mean_squared_error) &&
                node.contains("delta"))
                fail("tensor-input", kind + " does not accept delta");
            if ((op.op == t::GraphOp::masked_mean_squared_error || op.op == t::GraphOp::masked_huber_loss) && node.contains("emptyPolicy")) {
                const auto& policy=node.at("emptyPolicy");
                if (!policy.is_string() || (policy!="error" && policy!="zero"))
                    fail("tensor-input", "emptyPolicy must be error or zero");
                params.masked_empty_zero = policy=="zero";
            }
            if ((op.op == t::GraphOp::mean_huber_loss || op.op == t::GraphOp::masked_huber_loss) && node.contains("delta")) {
                params.huber_delta = graph_number(node.at("delta"));
                if (params.huber_delta <= 0) fail("tensor-input", "Huber delta must be finite and positive");
            }
            if (node.contains("epsilon")) {
                if (op.op == t::GraphOp::l2_norm || op.op == t::GraphOp::cosine_similarity ||
                    op.op == t::GraphOp::dot || op.op == t::GraphOp::l2_distance || op.op == t::GraphOp::l1_distance)
                    fail("tensor-input", kind + " does not accept epsilon");
                params.epsilon = graph_number(node.at("epsilon"));
                if (params.epsilon <= 0) fail("tensor-input", "epsilon must be positive");
            }
            if (node.contains("causal")) {
                if (!node.at("causal").is_boolean()) fail("tensor-input", "causal must be a boolean");
                params.causal = node.at("causal").get<bool>();
            }
            if (node.contains("causalOffset"))
                params.causal_offset = graph_size(node.at("causalOffset"));
            if ((op.op == t::GraphOp::sum || op.op == t::GraphOp::mean ||
                 op.op == t::GraphOp::reduce_max || op.op == t::GraphOp::reduce_min ||
                 op.op == t::GraphOp::l2_norm || op.op == t::GraphOp::cosine_similarity ||
                 op.op == t::GraphOp::dot || op.op == t::GraphOp::l2_distance || op.op == t::GraphOp::l1_distance) && node.contains("keepDims")) {
                if (!node.at("keepDims").is_boolean()) fail("tensor-input", "keepDims must be a boolean");
                params.keep_dims = node.at("keepDims").get<bool>();
            }
            if (op.op == t::GraphOp::transpose) {
                if (!node.contains("permutation")) fail("tensor-input", "transpose requires permutation");
                params.permutation = graph_shape(node.at("permutation"), "permutation");
            }
            if (op.op == t::GraphOp::reshape) {
                if (!node.contains("shape")) fail("tensor-input", "reshape requires its exact shape");
                params.reshape_shape = graph_shape(node.at("shape"), "reshape shape");
            }
            if (op.op == t::GraphOp::index_select || op.op == t::GraphOp::gather ||
                op.op == t::GraphOp::scatter_add || op.op == t::GraphOp::scatter_mean || op.op == t::GraphOp::scatter_sum) {
                if (!params.axis || !node.contains("indices")) {
                    if (op.op == t::GraphOp::scatter_add || op.op == t::GraphOp::scatter_mean || op.op == t::GraphOp::scatter_sum)
                        fail("tensor-input", kind + " requires axis and indices");
                    fail("tensor-input", "index_select and gather require axis and indices");
                }
                const auto& indices = node.at("indices");
                if (!indices.is_array() || indices.size() > max_elements)
                    fail("tensor-input", "indices must be a bounded array");
                if (indices.size() > max_total_elements - total)
                    fail("tensor-input", "graph input budget exceeded");
                total += indices.size();
                params.selected_indices.reserve(indices.size());
                for (const auto& index : indices) params.selected_indices.push_back(graph_index(index));
                if (op.op == t::GraphOp::gather) {
                    if (!node.contains("indicesShape")) fail("tensor-input", "gather requires indicesShape");
                    params.gather_indices_shape = graph_shape(node.at("indicesShape"), "indicesShape");
                } else if (node.contains("indicesShape")) {
                    if (op.op == t::GraphOp::scatter_add || op.op == t::GraphOp::scatter_mean || op.op == t::GraphOp::scatter_sum)
                        fail("tensor-input", kind + " does not accept indicesShape");
                    fail("tensor-input", "index_select does not accept indicesShape");
                }
            }
            if (op.op == t::GraphOp::broadcast_to) {
                if (!node.contains("shape")) fail("tensor-input", "broadcast_to requires its exact shape");
                params.broadcast_target = graph_shape(node.at("shape"), "broadcast_to shape");
            }
            if (op.op == t::GraphOp::repeat_interleave) {
                if (!params.axis || !node.contains("counts"))
                    fail("tensor-input", "repeat_interleave requires axis and counts");
                const auto& counts = node.at("counts");
                if (!counts.is_array() || counts.size() > max_elements)
                    fail("tensor-input", "counts must be a bounded array");
                // One count per input-axis element, not one per rank.
                for (const auto& count : counts) params.repeat_counts.push_back(graph_size(count));
            }
            if (op.op == t::GraphOp::tile) {
                if (!node.contains("repetitions")) fail("tensor-input", "tile requires repetitions");
                params.tile_repetitions = graph_shape(node.at("repetitions"), "repetitions");
            }
            if (op.op == t::GraphOp::slice || op.op == t::GraphOp::slice_assign) {
                if (!params.axis || !node.contains("start") || !node.contains("end")) {
                    if (op.op == t::GraphOp::slice_assign)
                        fail("tensor-input", "slice_assign requires axis, start and end");
                    fail("tensor-input", "slice requires axis, start and end");
                }
                params.slice_first = graph_size(node.at("start"));
                params.slice_last = graph_size(node.at("end"));
                if (node.contains("stride")) params.slice_step = graph_size(node.at("stride"));
            }
            if (op.op == t::GraphOp::pad) {
                if (!node.contains("paddingBefore") || !node.contains("paddingAfter"))
                    fail("tensor-input", "pad requires paddingBefore and paddingAfter");
                params.padding_before = graph_shape(node.at("paddingBefore"), "paddingBefore");
                params.padding_after = graph_shape(node.at("paddingAfter"), "paddingAfter");
                if (node.contains("paddingValue"))
                    params.padding_value = graph_number(node.at("paddingValue"));
            }
            if (op.op == t::GraphOp::conv2d) {
                if (node.contains("stride")) params.convolution.stride = graph_spatial(node.at("stride"), "stride");
                if (node.contains("dilation")) params.convolution.dilation = graph_spatial(node.at("dilation"), "dilation");
                if (node.contains("padding")) params.convolution.padding = graph_padding(node.at("padding"));
                if (node.contains("groups")) {
                    params.convolution.groups = graph_size(node.at("groups"));
                    if (!params.convolution.groups) fail("tensor-input", "convolution groups must be positive");
                }
            }
            if (op.op == t::GraphOp::max_pool2d || op.op == t::GraphOp::average_pool2d) {
                if (node.contains("dilation")) fail("tensor-input", "pool2d does not support dilation");
                if (node.contains("kernel")) {
                    const auto kernel = graph_spatial(node.at("kernel"), "kernel");
                    params.pooling.kernel_h = kernel.h;
                    params.pooling.kernel_w = kernel.w;
                }
                if (node.contains("stride")) {
                    const auto stride = graph_spatial(node.at("stride"), "stride");
                    params.pooling.stride_h = stride.h;
                    params.pooling.stride_w = stride.w;
                }
                if (node.contains("padding")) {
                    const auto padding = graph_padding(node.at("padding"));
                    params.pooling.padding_top = padding.top;
                    params.pooling.padding_bottom = padding.bottom;
                    params.pooling.padding_left = padding.left;
                    params.pooling.padding_right = padding.right;
                }
                if (node.contains("countIncludePad") && !node.at("countIncludePad").is_null()) {
                    if (!node.at("countIncludePad").is_boolean()) fail("tensor-input", "countIncludePad must be a boolean or null");
                    params.pooling.count_include_pad = node.at("countIncludePad").get<bool>();
                }
            }
            if(op.op==t::GraphOp::conv_transpose2d) {
                auto& conv=params.transposed_convolution;
                if(node.contains("stride"))conv.stride=graph_spatial(node.at("stride"),"stride");
                if(node.contains("padding"))conv.padding=graph_padding(node.at("padding"));
                if(node.contains("dilation"))conv.dilation=graph_spatial(node.at("dilation"),"dilation");
                if(node.contains("groups"))conv.groups=graph_size(node.at("groups"));
                if(node.contains("outputPadding")) {
                    const auto out=graph_shape(node.at("outputPadding"),"outputPadding");
                    if(out.size()!=2)fail("tensor-input","outputPadding requires [height,width]");
                    conv.output_padding={out[0],out[1]};
                }
            }
            if(op.op==t::GraphOp::group_norm && node.contains("groups"))
                params.groups=graph_size(node.at("groups"));
            if(op.op==t::GraphOp::dropout) {
                if(node.contains("rate"))params.dropout_rate=graph_number(node.at("rate"));
                if(node.contains("seed")) {
                    const auto& seed=node.at("seed");
                    if(!seed.is_number_integer() || seed<0 || seed>UINT32_MAX)
                        fail("tensor-input","seed must be a uint32");
                    params.seed=seed.get<std::uint32_t>();
                }
                if(node.contains("training")) {
                    if(!node.at("training").is_boolean())fail("tensor-input","training must be boolean");
                    params.training=node.at("training").get<bool>();
                }
            }
            if(op.op==t::GraphOp::resize_nearest || op.op==t::GraphOp::resize_bilinear) {
                if(!node.contains("size"))fail("tensor-input","resize requires size [height,width]");
                const auto size=graph_spatial(node.at("size"),"resize size");
                params.resize.output_h=size.h;params.resize.output_w=size.w;
                if(node.contains("coordinateMode")) {
                    if(!node.at("coordinateMode").is_string())fail("tensor-input","coordinateMode must be a string");
                    const auto mode=node.at("coordinateMode").get<string>();
                    if(mode=="align_corners")params.resize.coordinates=t::Resize2dCoordinates::align_corners;
                    else if(mode!="half_pixel")fail("tensor-input","unknown resize coordinateMode");
                }
            }
            if(op.op==t::GraphOp::tensordot) {
                if(!node.contains("axesA") || !node.contains("axesB"))fail("tensor-input","tensordot requires axesA and axesB");
                params.axes_a=graph_shape(node.at("axesA"),"axesA");
                params.axes_b=graph_shape(node.at("axesB"),"axesB");
            }
            id = take_graph_result(graph.operation(op.op, inputs, params));
        }
        ids.emplace(name, id);
    }

    std::vector<t::InputBinding> bindings;
    for (std::size_t i = 0; i < owners.size(); ++i)
        bindings.push_back({input_ids[i], std::as_const(owners[i]).view()});
    std::vector<t::NodeId> output_ids;
    std::vector<string> output_names;
    for (const auto& output : outputs) {
        auto name = graph_name(output);
        const auto found = ids.find(name);
        if (found == ids.end()) fail("tensor-input", "unknown graph output: " + name);
        output_ids.push_back(found->second);
        output_names.push_back(std::move(name));
    }
    std::optional<t::NodeId> loss_id;
    string loss_name;
    std::vector<t::NodeId> gradient_ids;
    std::vector<string> gradient_names;
    if (request.contains("gradients")) {
        if (options.tensor_backend != "cpu") fail("tensor-backend", "graph gradients require the CPU backend");
        const auto& gradients = request.at("gradients");
        if (!gradients.is_object() || !gradients.contains("loss") || !gradients.contains("wrt") ||
            !gradients.at("wrt").is_array() || gradients.at("wrt").empty() || gradients.at("wrt").size() > max_nodes)
            fail("tensor-input", "gradients requires a scalar loss ID and a nonempty bounded wrt array");
        loss_name = graph_name(gradients.at("loss"));
        auto found = ids.find(loss_name);
        if (found == ids.end()) fail("tensor-input", "unknown gradient loss: " + loss_name);
        loss_id = found->second;
        for (const auto& item : gradients.at("wrt")) {
            auto name = graph_name(item);
            found = ids.find(name);
            if (found == ids.end()) fail("tensor-input", "unknown gradient target: " + name);
            gradient_ids.push_back(found->second);
            gradient_names.push_back(std::move(name));
        }
    }
    // A requested output's declared shape is already known. Apply the
    // public output bound before a backend allocates or computes it.
    // Unrequested graph branches retain their existing reachability semantics.
    std::size_t total_output_elements = 0;
    const auto account_output = [&](t::NodeId id) {
        const auto count = graph_output_count(graph.nodes()[id].shape);
        if (count > max_total_elements - total_output_elements)
            fail("tensor-graph", "graph output budget exceeded");
        total_output_elements += count;
    };
    for (const auto id : output_ids) account_output(id);
    if (loss_id) {
        // Differentiation returns the declared shape of every requested
        // wrt node, even an unrelated node's zero gradient. Apply the
        // same serialized-output bound before gradient allocation.
        const auto& loss = graph.nodes()[*loss_id];
        if (loss.dtype != t::DType::f32 || !loss.shape.empty())
            fail("tensor-graph", "Loss must be a scalar f32 node");
        for (const auto id : gradient_ids) account_output(id);
    }
    auto results = [&]() {
#if defined(CX_WITH_TENSOR_CUDA)
        if (options.tensor_backend == "cuda")
            return take_graph_result(t::execute_cuda_graph(graph, bindings, output_ids));
#endif
        if(options.tensor_backend=="ggml")return take_graph_result(t::ggml_graph_execute(graph,bindings,output_ids));
        return take_graph_result(graph.execute(bindings, output_ids));
    }();
    Json named = Json::array();
    for (std::size_t i = 0; i < results.size(); ++i) {
        auto output = graph_tensor_json(results[i]);
        output["id"] = output_names[i];
        named.push_back(std::move(output));
    }
    Json report{{"format", "cx-tensor-result/1"}, {"backend", options.tensor_backend},
                {"outputs", std::move(named)}};
    if (loss_id) {
        auto gradients = take_graph_result(t::differentiate(graph, bindings, *loss_id, gradient_ids));
        Json values = Json::array();
        for (std::size_t i = 0; i < gradients.size(); ++i) {
            auto value = graph_tensor_json(gradients[i]);
            value["id"] = gradient_names[i];
            values.push_back(std::move(value));
        }
        report["gradients"] = {{"loss", loss_name}, {"values", std::move(values)}};
    }
    return report;
}
} // namespace cx
