// SPDX-License-Identifier: Apache-2.0
#include "../examples/cx-tensor-gpui/application.hpp"
#include "../examples/cx-tensor-gpui/assets.hpp"

#include <cassert>
#include <optional>

int main() {
    using namespace cx_tensor_gpui_example;
    auto logger=std::make_shared<cx::logging::Logger>();
    auto logs=std::make_shared<cx::logging::RingSink>(16);
    (void)logger->add_sink(logs);
    Workbench app(application_assets(),logs,logger);
    std::optional<ActivationOp> selected;
    std::uint64_t started_id=0;
    std::uint64_t started_version=0;
    std::string input;
    app.start=[&](std::string matrix,std::uint64_t version,std::uint64_t id,ActivationOp op) {
        selected=op;
        started_version=version;
        started_id=id;
        input=std::move(matrix);
    };

    app.cycle_activation();
    assert(app.activation==ActivationOp::silu);
    app.begin();
    assert(app.busy && selected==ActivationOp::silu);
    app.cycle_activation();
    assert(app.activation==ActivationOp::silu);
    auto snapshot=compute_activation(input,*selected);
    assert(snapshot && snapshot->operation==ActivationOp::silu);
    assert(snapshot->output_metadata.find("silu")!=std::string::npos);
    assert(app.complete(started_id,started_version,std::move(snapshot)));
    assert(!app.busy);
    assert(app.table->model().columns()[2].title=="SiLU [0]");
    assert(app.status.find("silu completed")!=std::string::npos);
    assert(app.metadata->text().find("silu")!=std::string::npos);

    app.cycle_activation();
    app.begin();
    assert(selected==ActivationOp::gelu);
    const auto stale=started_id;
    app.stop();
    assert(!app.complete(stale,started_version,compute_activation(input,ActivationOp::gelu)));
    assert(app.table->model().columns()[2].title=="SiLU [0]");
    app.cycle_activation();
    app.begin();
    assert(selected==ActivationOp::tanh);
    assert(app.complete(started_id,started_version,compute_activation(input,*selected)));
    assert(app.table->model().columns()[2].title=="Tanh [0]");
    app.cycle_activation();
    app.begin();
    assert(selected==ActivationOp::relu);
    auto relu=compute_activation("-2 3\n0 1",*selected);
    assert(relu && relu->rows[0].cells[2]=="0.000000" && relu->rows[0].cells[4]=="3.000000");
    assert(app.complete(started_id,started_version,std::move(relu)));
    assert(app.table->model().columns()[2].title=="ReLU [0]");
    assert(app.metadata->text().find("relu")!=std::string::npos);
    app.cycle_activation();
    assert(app.activation==ActivationOp::sigmoid);
    return 0;
}
