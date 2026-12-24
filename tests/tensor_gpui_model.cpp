#define CX_TENSOR_GPUI_MODEL_TEST
#include "../examples/cx-tensor-gpui/main.cpp"

#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>
#include <variant>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void test_tensor_table_mapping() {
    using namespace cx_tensor_gpui_example;
    auto table = compute_table();
    const auto& model = table.model();
    require(model.rows().size() == 4, "row count");
    require(model.columns().size() == 7, "column count");
    require(model.columns()[1].title == "Input [0]", "input column title");
    require(model.columns()[2].title == "Sigmoid [0]", "output column title");
    require(model.rows()[0].id == 0, "stable first row ID");
    require(model.rows()[3].id == 3, "stable last row ID");
    require(model.rows()[0].cells[1] == "-4.000000", "input mapping");
    require(model.rows()[0].cells[6] == "0.500000", "sigmoid zero mapping");
    require(model.rows()[1].cells[4] == "0.880797", "sigmoid two mapping");
    for (const auto& row : model.rows()) {
        require(row.cells.size() == model.columns().size(), "normalized cell count");
        for (std::size_t c = 1; c < row.cells.size(); c += 2) {
            const double input = std::stod(row.cells[c]);
            const double output = std::stod(row.cells[c + 1]);
            const double expected = 1.0 / (1.0 + std::exp(-input));
            require(std::abs(output - expected) < 0.000002, "CPU sigmoid value");
        }
    }
}

void test_activation_selection() {
    using namespace cx_tensor_gpui_example;
    for (auto op : {ActivationOp::sigmoid, ActivationOp::silu, ActivationOp::gelu, ActivationOp::tanh}) {
        const auto table = compute_table(op);
        const auto& model = table.model();
        require(model.columns()[2].title == std::string(activation_title(op)) + " [0]", "activation header");
        for (const auto& row : model.rows()) {
            for (std::size_t c = 1; c < row.cells.size(); c += 2) {
                const double input = std::stod(row.cells[c]);
                const double output = std::stod(row.cells[c + 1]);
                double expected{};
                switch (op) {
                case ActivationOp::sigmoid: expected = 1.0 / (1.0 + std::exp(-input)); break;
                case ActivationOp::silu: expected = input / (1.0 + std::exp(-input)); break;
                case ActivationOp::gelu: expected = 0.5 * input * (1.0 + std::erf(input / std::sqrt(2.0))); break;
                case ActivationOp::tanh: expected = std::tanh(input); break;
                }
                require(std::abs(output - expected) < 0.000002, "selected CPU activation value");
            }
        }
    }
}

void test_scene_mapping() {
    auto table = cx_tensor_gpui_example::compute_table();
    const auto& model = table.model();
    cx::gpui::Scene scene;
    cx_tensor_gpui_example::render_table(model, scene);
    require(scene.complete(), "complete scene");
    std::size_t text_count = 0;
    for (const auto& command : scene.commands()) {
        if (const auto* text = std::get_if<cx::gpui::DrawText>(&command)) {
            const auto column_count = model.columns().size();
            const auto row = text_count / column_count;
            const auto column = text_count % column_count;
            require(row <= model.rows().size(), "unexpected scene text");
            const auto& expected = row == 0 ? model.columns()[column].title
                                            : model.rows()[row - 1].cells[column];
            require(text->text == expected, "scene text matches table");
            ++text_count;
        }
    }
    require(text_count == (model.rows().size() + 1) * model.columns().size(),
            "all headers and cells rendered");
}

void test_scene_capacity_failure() {
    auto table = cx_tensor_gpui_example::compute_table();
    cx::gpui::Scene scene(1);
    bool failed = false;
    try {
        cx_tensor_gpui_example::render_table(table.model(), scene);
    } catch (const std::runtime_error&) {
        failed = true;
    }
    require(failed, "scene overflow reported");
}
} // namespace

int main() {
    try {
        test_tensor_table_mapping();
        test_activation_selection();
        test_scene_mapping();
        test_scene_capacity_failure();
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
