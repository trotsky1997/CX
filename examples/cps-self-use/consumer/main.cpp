// SPDX-License-Identifier: Apache-2.0
#include <cx/model.hpp>
#include <cx/async.hpp>
#include <cx/logging.hpp>
#include <cx/tensor_model.hpp>
#include <cx/gpui_logging.hpp>
#include <cx/tensor/tensor.hpp>
#include <cx/tensor/activation.hpp>
#include <cx/gpui/data_table_element.hpp>
#include <cx/gpui/view_context.hpp>
#include <array>
#include <iostream>

struct Observation {
    int rows{}; float sigmoid{}; std::size_t commands{};
    std::string tensor_metadata;
    static constexpr auto cx_fields() {
        return cx::model::fields(cx::model::field<&Observation::rows>("rows"),
            cx::model::field<&Observation::sigmoid>("sigmoid"),
            cx::model::field<&Observation::commands>("commands"),
            cx::model::field<&Observation::tensor_metadata>("tensorMetadata"));
    }
};
struct Preview {
    std::shared_ptr<cx::gpui::DataTableState> table;
    cx::gpui::Element render(cx::gpui::Context<Preview>& context) {
        auto element=cx::gpui::DataTableElement("installed/tensor",table);
        element.on_changed([context](const cx::gpui::DataTableChanged&,cx::gpui::EventContext&) { context.notify(); });
        return element.render();
    }
};
int main() {
    // Includes and library products come only from the installed CPS packages.
    // The Tensor owning/result types use Core; no checkout include is added.
    auto allocated=cx::tensor::Tensor::allocate(cx::tensor::DType::f32,{2,2});
    if(!allocated) return 1;
    auto input=std::move(*allocated);
    const std::array<float,4> values{-2,0,2,4};
    for(std::size_t row=0;row<2;++row) for(std::size_t column=0;column<2;++column) {
        const std::array<std::size_t,2> index{row,column};
        if(!cx::tensor::write_f32(input.view(),index,values[row*2+column])) return 1;
    }
    const auto& readable=input;
    auto activated=cx::tensor::activate(readable.view(),cx::tensor::ActivationOp::sigmoid);
    if(!activated) return 1;
    const auto& output=*activated;
    const std::array<std::size_t,2> selected{0,1};
    auto midpoint=cx::tensor::read_f32(output.view(),selected); if(!midpoint) return 1;
    std::vector<cx::gpui::DataTableRow> rows;
    for(std::size_t row=0;row<2;++row) {
        cx::gpui::DataTableRow record; record.id=row+1;
        record.cells.push_back(std::to_string(row));
        for(std::size_t column=0;column<2;++column) {
            const std::array<std::size_t,2> index{row,column};
            auto value=cx::tensor::read_f32(output.view(),index); if(!value) return 1;
            record.cells.push_back(std::to_string(*value));
        }
        rows.push_back(std::move(record));
    }
    auto table=std::make_shared<cx::gpui::DataTableState>(
        std::vector<cx::gpui::DataTableColumn>{{"Row",80,40,120},{"Column 0",160,80,220},{"Column 1",160,80,220}},
        std::move(rows));
    cx::gpui::View<Preview> view(Preview{table});
    cx::gpui::Scene scene; std::string error;
    for(unsigned frame=0;frame<12;++frame) {
        scene.clear(); if(!view.draw(scene,{0,0,480,180},error)) { std::cerr<<error<<'\n'; return 1; }
        if(!view.needs_frame()) break;
    }
    if(view.needs_frame()) return 1;
    auto metadata=cx::tensor::model_tensor_metadata(output,{},"activated");
    if(!metadata) return 1;
    auto encoded_metadata=cx::tensor::encode_model_tensor_metadata_json(*metadata);
    if(!encoded_metadata) return 1;
    auto logger=std::make_shared<cx::logging::Logger>();
    auto ring=std::make_shared<cx::logging::RingSink>(8);
    (void)logger->add_sink(ring);
    cx::gpui::UiLog ui_log(logger);
    (void)ui_log.record(cx::logging::Level::info,"CPS tensor projection rendered");

    auto json=cx::model::dump_json(Observation{2,*midpoint,scene.commands().size(),std::move(*encoded_metadata)});
    if(!json) return 1;
    auto queue=cx::async::make_channel<std::string>(1);
    if(!queue || !queue->sender.try_send(*json)) return 1;
    auto received=queue->receiver.receive_for(std::chrono::seconds(1));
    if(!received || !*received) return 1;
    std::cout<<**received<<'\n';
}
