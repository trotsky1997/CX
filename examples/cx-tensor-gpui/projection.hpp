#pragma once
#include <cx/tensor/tensor.hpp>
#include <cx/tensor/activation.hpp>
#include <cx/gpui/data_table.hpp>
#include <cx/gpui/scene.hpp>
#include <cx/gpui/style.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cx_tensor_gpui_example {

using cx::tensor::ActivationOp;

inline std::string_view activation_title(ActivationOp operation) noexcept {
    switch(operation) {
    case ActivationOp::sigmoid: return "Sigmoid";
    case ActivationOp::silu: return "SiLU";
    case ActivationOp::gelu: return "GELU";
    case ActivationOp::tanh: return "Tanh";
    case ActivationOp::relu: return "ReLU";
    }
    return "Unknown";
}

inline std::string_view activation_name(ActivationOp operation) noexcept {
    switch(operation) {
    case ActivationOp::sigmoid: return "sigmoid";
    case ActivationOp::silu: return "silu";
    case ActivationOp::gelu: return "gelu";
    case ActivationOp::tanh: return "tanh";
    case ActivationOp::relu: return "relu";
    }
    return "unknown";
}

// The table owns its strings. No tensor views escape the computation.
class ActivationTable {
    cx::gpui::DataTableModel table_;

    static std::string format(float value) {
        std::ostringstream out;
        out.imbue(std::locale::classic());
        out << std::fixed << std::setprecision(6) << value;
        return out.str();
    }

    static float read_cell(cx::tensor::TensorView view,
                           std::size_t row, std::size_t column) {
        const std::array<std::size_t, 2> index{row, column};
        auto result = cx::tensor::read_f32(view, index);
        if (!result) throw std::runtime_error("Cannot read F32 tensor cell");
        return result.value();
    }

public:
    ActivationTable(cx::tensor::TensorView input,
                    cx::tensor::TensorView output,
                    std::size_t rows, std::size_t columns,
                    ActivationOp operation = ActivationOp::sigmoid)
        : table_(make_columns(columns, operation), make_rows(input, output, rows, columns),
                 30.0F, 300.0F, 1) {}

    static std::vector<cx::gpui::DataTableColumn> make_columns(std::size_t count, ActivationOp operation = ActivationOp::sigmoid) {
        std::vector<cx::gpui::DataTableColumn> columns;
        columns.push_back({"Tensor row", 112.0F, 80.0F, 180.0F});
        for (std::size_t c = 0; c < count; ++c) {
            const auto suffix = " [" + std::to_string(c) + "]";
            columns.push_back({"Input" + suffix, 128.0F, 96.0F, 220.0F});
            columns.push_back({std::string(activation_title(operation)) + suffix, 128.0F, 96.0F, 220.0F});
        }
        return columns;
    }

    static std::vector<cx::gpui::DataTableRow> make_rows(
        cx::tensor::TensorView input, cx::tensor::TensorView output,
        std::size_t rows, std::size_t columns) {
        std::vector<cx::gpui::DataTableRow> result;
        result.reserve(rows);
        for (std::size_t r = 0; r < rows; ++r) {
            cx::gpui::DataTableRow row;
            row.id = static_cast<std::uint64_t>(r);
            row.cells.push_back(std::to_string(r));
            for (std::size_t c = 0; c < columns; ++c) {
                row.cells.push_back(format(read_cell(input, r, c)));
                row.cells.push_back(format(read_cell(output, r, c)));
            }
            result.push_back(std::move(row));
        }
        return result;
    }

    const cx::gpui::DataTableModel& model() const noexcept { return table_; }
};

inline ActivationTable compute_table(ActivationOp operation = ActivationOp::sigmoid) {
    constexpr std::size_t rows = 4;
    constexpr std::size_t columns = 3;
    auto allocated = cx::tensor::Tensor::allocate(cx::tensor::DType::f32, {rows, columns});
    if (!allocated) throw std::runtime_error("Cannot allocate input tensor");
    auto input = std::move(allocated.value());
    const std::array<float, rows * columns> values{
        -4.0F, -2.0F, 0.0F,
         1.0F,  2.0F, 4.0F,
        -1.0F,  0.5F, 3.0F,
        -3.0F, -0.5F, 1.5F
    };
    for (std::size_t r = 0; r < rows; ++r) {
        for (std::size_t c = 0; c < columns; ++c) {
            const std::array<std::size_t, 2> index{r, c};
            auto written = cx::tensor::write_f32(input.view(), index, values[r * columns + c]);
            if (!written) throw std::runtime_error("Cannot write input tensor");
        }
    }
    const auto& const_input = input;
    auto activated = cx::tensor::activate(const_input.view(), operation);
    if (!activated) throw std::runtime_error("CPU " + std::string(activation_name(operation)) + " failed");
    const auto& output = activated.value();
    return ActivationTable(const_input.view(), output.view(), rows, columns, operation);
}

// Emit a complete table scene into a caller-owned scene. Coordinates are in
// logical pixels. The caller chooses the platform presentation backend.
inline void render_table(const cx::gpui::DataTableModel& model, cx::gpui::Scene& scene) {
    using namespace cx::gpui;
    constexpr float header_height = 36.0F;
    constexpr float padding = 8.0F;
    const auto background = rgb(0x171c24);
    const auto alternate = rgb(0x202936);
    const auto header = rgb(0x293342);
    const auto foreground = rgb(0xf0f3f7);
    const auto grid = rgb(0x3b4554);
    const auto require = [](bool ok) {
        if (!ok) throw std::runtime_error("GPUI scene command capacity exceeded");
    };
    const auto draw_cell = [&](float x, float y, float width, float height,
                               Color fill, const std::string& label) {
        require(scene.rect(DrawRect{{x, y, width, height}, grid, 0.0F}));
        require(scene.rect(DrawRect{{x + 1.0F, y + 1.0F, width - 2.0F, height - 2.0F}, fill, 0.0F}));
        require(scene.text(DrawText{{x + padding, y + 7.0F}, label, foreground, 14.0F}));
    };
    float x = 0.0F;
    for (const auto& column : model.columns()) {
        draw_cell(x, 0.0F, column.width, header_height, header, column.title);
        x += column.width;
    }
    for (std::size_t r = 0; r < model.rows().size(); ++r) {
        const auto& row = model.rows()[r];
        const float y = header_height + static_cast<float>(r) * model.row_height();
        x = 0.0F;
        for (std::size_t c = 0; c < model.columns().size(); ++c) {
            const auto width = model.columns()[c].width;
            draw_cell(x, y, width, model.row_height(), r % 2 ? alternate : background,
                      row.cells[c]);
            x += width;
        }
    }
}

} // namespace cx_tensor_gpui_example



