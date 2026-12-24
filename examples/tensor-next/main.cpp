#include <cx/tensor/graph.hpp>

#include <array>
#include <iostream>
#include <span>

int main() {
    using namespace cx::tensor;

    auto left_result = Tensor::allocate(DType::f32, Shape{2, 3});
    if (!left_result) {
        std::cerr << "Failed to allocate the left input tensor\n";
        return 1;
    }
    Tensor left = std::move(left_result).value();

    auto right_result = Tensor::allocate(DType::f32, Shape{3, 2});
    if (!right_result) {
        std::cerr << "Failed to allocate the right input tensor\n";
        return 1;
    }
    Tensor right = std::move(right_result).value();

    constexpr std::array<float, 6> left_values{1.0F, -2.0F, 3.0F,
                                               4.0F,  0.5F, -1.0F};
    constexpr std::array<float, 6> right_values{2.0F, 1.0F, -1.0F,
                                                3.0F,  0.5F, 2.0F};

    for (std::size_t row = 0; row < 2; ++row) {
        for (std::size_t column = 0; column < 3; ++column) {
            const std::array<std::size_t, 2> index{row, column};
            auto written = write_f32(left.view(), index,
                                     left_values[row * 3 + column]);
            if (!written) {
                std::cerr << "Failed to write the left input tensor\n";
                return 1;
            }
        }
    }

    for (std::size_t row = 0; row < 3; ++row) {
        for (std::size_t column = 0; column < 2; ++column) {
            const std::array<std::size_t, 2> index{row, column};
            auto written = write_f32(right.view(), index,
                                     right_values[row * 2 + column]);
            if (!written) {
                std::cerr << "Failed to write the right input tensor\n";
                return 1;
            }
        }
    }

    Graph graph;
    auto left_node_result = graph.input(DType::f32, Shape{2, 3});
    if (!left_node_result) {
        std::cerr << "Failed to add the left graph input\n";
        return 1;
    }
    const NodeId left_node = std::move(left_node_result).value();

    auto right_node_result = graph.input(DType::f32, Shape{3, 2});
    if (!right_node_result) {
        std::cerr << "Failed to add the right graph input\n";
        return 1;
    }
    const NodeId right_node = std::move(right_node_result).value();

    const std::array<NodeId, 2> matmul_inputs{left_node, right_node};
    auto product_node_result = graph.operation(GraphOp::matmul, matmul_inputs);
    if (!product_node_result) {
        std::cerr << "Failed to add the matrix multiplication operation\n";
        return 1;
    }
    const NodeId product_node = std::move(product_node_result).value();

    const std::array<NodeId, 1> relu_inputs{product_node};
    auto output_node_result = graph.operation(GraphOp::relu, relu_inputs);
    if (!output_node_result) {
        std::cerr << "Failed to add the ReLU operation\n";
        return 1;
    }
    const NodeId output_node = std::move(output_node_result).value();

    const std::array<InputBinding, 2> bindings{{
        {left_node, left.view()},
        {right_node, right.view()},
    }};
    const std::array<NodeId, 1> outputs{output_node};
    auto execution_result = graph.execute(bindings, outputs);
    if (!execution_result) {
        std::cerr << "Graph execution failed\n";
        return 1;
    }
    auto result_tensors = std::move(execution_result).value();
    if (result_tensors.empty()) {
        std::cerr << "Graph execution returned no output tensor\n";
        return 1;
    }

    const Tensor& result = result_tensors.front();
    std::cout << "ReLU(left × right), shape 2×2:\n";
    for (std::size_t row = 0; row < 2; ++row) {
        for (std::size_t column = 0; column < 2; ++column) {
            const std::array<std::size_t, 2> index{row, column};
            auto value_result = read_f32(result.view(), index);
            if (!value_result) {
                std::cerr << "Failed to read the output tensor\n";
                return 1;
            }
            std::cout << value_result.value()
                      << (column == 0 ? "  " : "\n");
        }
    }
    return 0;
}
