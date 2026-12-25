#include <cx/tensor/ggml_graph_bridge.hpp>

#include <array>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <stop_token>
#include <utility>

using namespace cx::tensor;

namespace {
void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
        std::abort();
    }
}

template<class T>
T take(Result<T> result) {
    require(result.has_value(), "unexpected tensor or graph error");
    return std::move(*result);
}

Tensor make_matrix(Shape shape, std::span<const float> values) {
    auto tensor = take(Tensor::allocate(DType::f32, shape));
    require(shape.size() == 2 && shape[0] * shape[1] == values.size(), "invalid test shape");
    for (std::size_t row = 0; row < shape[0]; ++row) {
        for (std::size_t col = 0; col < shape[1]; ++col) {
            auto status = write_f32(tensor.view(), std::array<std::size_t, 2>{row, col},
                                    values[row * shape[1] + col]);
            require(status.has_value(), "tensor write failed");
        }
    }
    return tensor;
}

void check_matrix(const Tensor& tensor, Shape shape, std::span<const float> expected) {
    require(tensor.dtype() == DType::f32 && tensor.shape() == shape, "wrong output shape or dtype");
    for (std::size_t row = 0; row < shape[0]; ++row) {
        for (std::size_t col = 0; col < shape[1]; ++col) {
            auto value = read_f32(tensor.view(), std::array<std::size_t, 2>{row, col});
            require(value.has_value(), "tensor read failed");
            require(std::fabs(*value - expected[row * shape[1] + col]) < 1e-4f,
                    "incorrect output value");
        }
    }
}

void test_graph_execution() {
    Graph graph;
    const auto a = take(graph.input(DType::f32, {2, 3}));
    const auto b = take(graph.input(DType::f32, {3, 2}));
    const auto product = take(graph.operation(GraphOp::matmul, std::array<NodeId, 2>{a, b}));
    auto bias_tensor = make_matrix({2, 2}, std::array<float, 4>{1, -2, 3, -4});
    const auto bias = take(graph.constant(std::move(bias_tensor)));
    const auto added = take(graph.operation(GraphOp::add, std::array<NodeId, 2>{product, bias}));
    const auto activated = take(graph.operation(GraphOp::relu, std::array<NodeId, 1>{added}));
    const auto total = take(graph.operation(GraphOp::sum, std::array<NodeId, 1>{activated}));
    auto left = make_matrix({2, 3}, std::array<float, 6>{1, 2, 3, -1, 0, 2});
    auto right = make_matrix({3, 2}, std::array<float, 6>{1, 2, 3, 4, 5, 6});
    const std::array<InputBinding, 2> bindings{{{a, left.view()}, {b, right.view()}}};
    const std::array<NodeId, 3> outputs{product, activated, product};
    auto expected_product = std::array<float, 4>{22, 28, 9, 10};
    auto expected_activation = std::array<float, 4>{23, 26, 12, 6};
    auto reference = take(graph.execute(bindings, outputs));
    check_matrix(reference[0], {2, 2}, expected_product);
    check_matrix(reference[1], {2, 2}, expected_activation);
    GgmlGraphOptions options;
    options.fallback = GgmlFallback::cpu;
    auto result = take(ggml_graph_execute(graph, bindings, outputs, options));
    require(result.size() == 3, "wrong output count");
    check_matrix(result[0], {2, 2}, expected_product);
    check_matrix(result[1], {2, 2}, expected_activation);
    check_matrix(result[2], {2, 2}, expected_product);

    // Exercise the backend without allowing fallback when it is compiled in.
    options.fallback = GgmlFallback::disabled;
    auto strict = ggml_graph_execute(graph, bindings, outputs, options);
    if (ggml_graph_bridge_available()) {
        require(strict.has_value(), "ggml backend execution failed");
        check_matrix((*strict)[0], {2, 2}, expected_product);
        check_matrix((*strict)[1], {2, 2}, expected_activation);
    } else {
        require(!strict, "unavailable backend unexpectedly succeeded");
    }
    const std::array<NodeId, 1> sum_output{total};
    options.fallback = GgmlFallback::cpu;
    auto sum = take(ggml_graph_execute(graph, bindings, sum_output, options));
    require(sum.size() == 1 && sum[0].shape().empty(), "sum must be scalar");
    auto scalar = read_f32(sum[0].view(), std::span<const std::size_t>{});
    require(scalar && std::fabs(*scalar - 67.0f) < 1e-4f, "incorrect sum");
}

void test_extra_operations() {
    Graph graph;
    auto input = take(graph.input(DType::f32, {2, 2}));
    GraphParameters transpose;
    transpose.permutation = {1, 0};
    auto swapped = take(graph.operation(GraphOp::transpose, std::array<NodeId,1>{input}, transpose));
    auto tanh = take(graph.operation(GraphOp::tanh, std::array<NodeId,1>{swapped}));
    auto probabilities = take(graph.operation(GraphOp::softmax, std::array<NodeId,1>{input}));
    GraphParameters mean;
    mean.axis = 1;
    auto means = take(graph.operation(GraphOp::mean, std::array<NodeId,1>{input}, mean));
    GraphParameters reshape;
    reshape.reshape_shape = {4};
    auto flat = take(graph.operation(GraphOp::reshape, std::array<NodeId,1>{swapped}, reshape));
    auto tensor = make_matrix({2,2}, std::array<float,4>{0, 1, 2, 3});
    auto bindings = std::array<InputBinding,1>{{{input,tensor.view()}}};
    auto requested = std::array<NodeId,4>{tanh,probabilities,means,flat};
    GgmlGraphOptions options;
    if (!ggml_graph_bridge_available()) options.fallback = GgmlFallback::cpu;
    auto result = take(ggml_graph_execute(graph,bindings,requested,options));
    check_matrix(result[0], {2,2}, std::array<float,4>{0,std::tanh(2.0f),std::tanh(1.0f),std::tanh(3.0f)});
    check_matrix(result[1], {2,2}, std::array<float,4>{0.26894142f,0.73105858f,0.26894142f,0.73105858f});
    require(result[2].shape()==Shape{2} && result[3].shape()==Shape{4},"wrong reduction/reshape output");
    auto first = read_f32(result[2].view(), std::array<std::size_t,1>{0});
    auto second = read_f32(result[2].view(), std::array<std::size_t,1>{1});
    auto middle = read_f32(result[3].view(), std::array<std::size_t,1>{1});
    require(first && second && middle && *first == 0.5f && *second == 2.5f && *middle == 2, "bad mean or reshape");
    GraphParameters leading;
    leading.axis = 0;
    auto unsupported = take(graph.operation(GraphOp::softmax,std::array<NodeId,1>{input},leading));
    require(!ggml_graph_execute(graph,bindings,std::array<NodeId,1>{unsupported}),"strict leading-axis softmax");
}

void test_last_axis_contract() {
    Graph graph;
    auto x=take(graph.input(DType::f32,{2,3}));
    auto data=make_matrix({2,3},std::array<float,6>{-2,0,3,4,-1,2});
    std::array<InputBinding,1> bindings{{{x,data.view()}}};
    GraphParameters last;last.axis=1;last.epsilon=0.01f;
    std::vector<NodeId> outputs;
    for(auto op:{GraphOp::sigmoid,GraphOp::silu,GraphOp::tanh})
        outputs.push_back(take(graph.operation(op,std::array{x})));
    for(auto op:{GraphOp::softmax,GraphOp::layer_norm,GraphOp::rms_norm,GraphOp::mean})
        outputs.push_back(take(graph.operation(op,std::array{x},last)));
    GraphParameters trans;trans.permutation={1,0};
    outputs.push_back(take(graph.operation(GraphOp::transpose,std::array{x},trans)));
    GraphParameters flat;flat.reshape_shape={6};
    outputs.push_back(take(graph.operation(GraphOp::reshape,std::array{outputs.back()},flat)));
    outputs.push_back(take(graph.operation(GraphOp::mean,std::array{x})));
    auto expected=take(graph.execute(bindings,outputs));
    GgmlGraphOptions options;
    if(!ggml_graph_bridge_available())options.fallback=GgmlFallback::cpu;
    auto actual=take(ggml_graph_execute(graph,bindings,outputs,options));
    for(std::size_t i=0;i<expected.size();++i) {
        require(expected[i].shape()==actual[i].shape(),"wrong graph result shape");
        for(std::size_t j=0;j<take(elements(expected[i].shape()));++j) {
            auto at=index_from_linear(expected[i].shape(),j);
            auto a=take(read_f32(actual[i].view(),at)),b=take(read_f32(expected[i].view(),at));
            require(std::fabs(a-b)<0.002f,"strict ggml/eager parity");
        }
    }
    GraphParameters leading;leading.axis=0;
    auto op=take(graph.operation(GraphOp::softmax,std::array{x},leading));
    options.fallback=GgmlFallback::disabled;
    auto strict=ggml_graph_execute(graph,bindings,std::array{op},options);
    require(!strict && strict.error().code==ErrorCode::device,"unsupported axis must not silently run");
    options.fallback=GgmlFallback::cpu;
    auto fallback=take(ggml_graph_execute(graph,bindings,std::array{op},options));
    auto ref=take(graph.execute(bindings,std::array{op}));
    for(std::size_t i=0;i<6;++i) {
        auto at=index_from_linear(Shape{2,3},i);
        require(take(read_f32(ref.front().view(),at))==take(read_f32(fallback.front().view(),at)),"CPU fallback result");
    }
}
void test_fallback_and_errors() {
    Graph graph;
    const auto input = take(graph.input(DType::f32, {1, 2}));
    const auto output = take(graph.operation(GraphOp::sigmoid, std::array<NodeId, 1>{input}));
    auto tensor = make_matrix({1, 2}, std::array<float, 2>{0, 1});
    const std::array<InputBinding, 1> bindings{{{input, tensor.view()}}};
    const std::array<NodeId, 1> outputs{output};
    auto native = ggml_graph_execute(graph, bindings, outputs);
    if (ggml_graph_bridge_available()) {
        require(native.has_value(), "ggml sigmoid must execute in strict mode");
        check_matrix((*native)[0], {1, 2}, std::array<float, 2>{0.5f, 0.7310586f});
    } else {
        require(!native, "unavailable backend unexpectedly succeeded");
    }
    GgmlGraphOptions options;
    options.fallback = GgmlFallback::cpu;
    auto result = take(ggml_graph_execute(graph, bindings, outputs, options));
    check_matrix(result[0], {1, 2}, std::array<float, 2>{0.5f, 0.7310586f});
    require(!ggml_graph_execute(graph, {}, outputs, options), "missing input must fail");
    require(!ggml_graph_execute(graph, bindings, std::array<NodeId, 1>{9999}, options),
            "invalid output must fail");
    std::stop_source cancelled;
    cancelled.request_stop();
    require(!ggml_graph_execute(graph, bindings, outputs, options, cancelled.get_token()),
            "cancelled execution must fail");
    options.threads = 0;
    require(!ggml_graph_execute(graph, bindings, outputs, options), "invalid thread count must fail");
}
} // namespace

int main() {
    test_graph_execution();
    test_fallback_and_errors();
    test_extra_operations();
    test_last_axis_contract();
}
