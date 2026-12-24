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
    if (depth == shape.size()) shape.push_back(value.size());
    else if (shape[depth] != value.size()) fail("tensor-input", "tensor must be rectangular");
    for (const auto& child : value) read_nested(child, depth + 1, shape, data);
}

void advance_index(std::vector<std::size_t>& index, const t::Shape& shape) {
    for (std::size_t i = index.size(); i > 0; --i) {
        if (++index[i - 1] < shape[i - 1]) return;
        index[i - 1] = 0;
    }
}

t::Tensor read_graph_tensor(const Json& node, std::size_t& total) {
    if (!node.contains("value") && !node.contains("values"))
        fail("tensor-input", "input and constant nodes require value or values");
    if (node.contains("value") && node.contains("values"))
        fail("tensor-input", "provide only one of value and values");
    const auto& value = node.contains("value") ? node.at("value") : node.at("values");
    t::Shape shape;
    std::vector<float> data;
    if (node.contains("shape")) {
        const auto& dims = node.at("shape");
        if (!dims.is_array() || dims.size() > max_rank) fail("tensor-input", "invalid tensor shape");
        std::size_t count = 1;
        for (const auto& dim : dims) {
            const auto n = graph_size(dim);
            if (!n || count > max_elements / n) fail("tensor-input", "invalid or oversized tensor shape");
            shape.push_back(n);
            count *= n;
        }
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
        {"multihead_attention", {t::GraphOp::multihead_attention, 3, 4}},
        {"conv2d", {t::GraphOp::conv2d, 2, 3}},
        {"transpose", {t::GraphOp::transpose, 1}},
        {"reshape", {t::GraphOp::reshape, 1}}, {"mean", {t::GraphOp::mean, 1}},
        {"max_pool2d", {t::GraphOp::max_pool2d, 1}}, {"average_pool2d", {t::GraphOp::average_pool2d, 1}},
        {"conv_transpose2d",{t::GraphOp::conv_transpose2d,2,3}}, {"group_norm",{t::GraphOp::group_norm,3}},
        {"batch_norm",{t::GraphOp::batch_norm,5}}, {"dropout",{t::GraphOp::dropout,1}},
        {"resize_nearest",{t::GraphOp::resize_nearest,1}}, {"resize_bilinear",{t::GraphOp::resize_bilinear,1}},
        {"log_softmax",{t::GraphOp::log_softmax,1}}, {"tensordot",{t::GraphOp::tensordot,2}}
    };
    const auto found = operations.find(name);
    if (found == operations.end()) fail("tensor-input", "unknown graph operation: " + name);
    return found->second;
}

Json graph_tensor_json(const t::Tensor& tensor) {
    const auto& shape = tensor.shape();
    const auto count = take_graph_result(t::elements(shape));
    if (count > max_elements) fail("tensor-graph", "output exceeds element limit");
    Json values = Json::array();
    std::vector<std::size_t> index(shape.size(), 0);
    for (std::size_t i = 0; i < count; ++i) {
        const auto value = take_graph_result(t::read_f32(tensor.view(), index));
        values.push_back(std::isfinite(value) ? Json(value) : Json(nullptr));
        advance_index(index, shape);
    }
    return {{"dtype", "f32"}, {"shape", shape}, {"values", std::move(values)}};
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
    std::size_t total = 0;
    for (const auto& node : nodes) {
        if (!node.is_object() || !node.contains("id")) fail("tensor-input", "node requires id");
        const auto name = graph_name(node.at("id"));
        if (ids.contains(name)) fail("tensor-input", "duplicate graph ID: " + name);
        string kind;
        if (node.contains("op")) {
            if (!node.at("op").is_string()) fail("tensor-input", "node op must be a string");
            kind = node.at("op").get<string>();
        } else if (node.contains("type")) {
            if (!node.at("type").is_string()) fail("tensor-input", "node type must be a string");
            kind = node.at("type").get<string>();
        } else fail("tensor-input", "node requires op or type");
        t::NodeId id;
        if (kind == "input" || kind == "constant") {
            auto tensor = read_graph_tensor(node, total);
            if (kind == "constant") id = take_graph_result(graph.constant(std::move(tensor)));
            else {
                id = take_graph_result(graph.input(t::DType::f32, tensor.shape()));
                input_ids.push_back(id);
                owners.push_back(std::move(tensor));
            }
        } else {
            const auto op = graph_operation(kind);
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
            if (node.contains("axis") && !node.at("axis").is_null())
                params.axis = graph_size(node.at("axis"));
            if (node.contains("epsilon")) {
                params.epsilon = graph_number(node.at("epsilon"));
                if (params.epsilon <= 0) fail("tensor-input", "epsilon must be positive");
            }
            if (node.contains("causal")) {
                if (!node.at("causal").is_boolean()) fail("tensor-input", "causal must be a boolean");
                params.causal = node.at("causal").get<bool>();
            }
            if (node.contains("causalOffset"))
                params.causal_offset = graph_size(node.at("causalOffset"));
            if ((op.op == t::GraphOp::sum || op.op == t::GraphOp::mean) && node.contains("keepDims")) {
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
