// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/autograd.hpp>
#include <cx/tensor/gradient_accumulation.hpp>
#include <cx/tensor/ops.hpp>
#include <cx/tensor/matmul.hpp>
#include <cx/tensor/quantize.hpp>
#include <cx/tensor/gguf.hpp>
#include <cx/tensor/gguf_write.hpp>
#include <array>
#include <iostream>
using namespace cx::tensor;
int main(){
    const std::array<float,4> feature_values{1,2,3,4};const std::array<float,2> weight_values{0.2f,-0.1f},target_values{1,2};
    auto features=Tensor::from_bytes(DType::f32,{2,2},std::as_bytes(std::span(feature_values)));
    auto weights=Tensor::from_bytes(DType::f32,{2,1},std::as_bytes(std::span(weight_values)));
    auto targets=Tensor::from_bytes(DType::f32,{2,1},std::as_bytes(std::span(target_values)));auto bias=full({},0);
    if(!features||!weights||!targets||!bias)return 1;
    Graph graph;auto x=graph.input(DType::f32,{2,2}),w=graph.input(DType::f32,{2,1}),b=graph.input(DType::f32,{}),y=graph.input(DType::f32,{2,1});
    if(!x||!w||!b||!y)return 1;auto product=graph.operation(GraphOp::matmul,std::array{*x,*w});if(!product)return 1;
    auto prediction=graph.operation(GraphOp::add,std::array{*product,*b});if(!prediction)return 1;
    auto residual=graph.operation(GraphOp::sub,std::array{*prediction,*y});if(!residual)return 1;
    auto square=graph.operation(GraphOp::mul,std::array{*residual,*residual});if(!square)return 1;
    auto loss=graph.operation(GraphOp::sum,std::array{*square});if(!loss)return 1;
    const std::array bindings{InputBinding{*x,features->view()},InputBinding{*w,weights->view()},InputBinding{*b,bias->view()},InputBinding{*y,targets->view()}};
    GradientAccumulator accumulated;
    // Two equal microbatches are accumulated before the one optimizer update.
    if(!accumulated.accumulate_graph(graph,bindings,*loss,std::array{*w,*b}) ||
        !accumulated.accumulate_graph(graph,bindings,*loss,std::array{*w,*b}))return 1;
    auto gradient=accumulated.mean();if(!gradient){std::cerr<<gradient.error().message<<'\n';return 1;}
    auto weight_step=scale((*gradient)[0].view(),-0.01f),bias_step=scale((*gradient)[1].view(),-0.01f);if(!weight_step||!bias_step)return 1;
    auto next_weights=binary(BinaryOp::add,weights->view(),weight_step->view()),next_bias=binary(BinaryOp::add,bias->view(),bias_step->view());if(!next_weights||!next_bias)return 1;
    auto compressed=quantize(next_weights->view(),QuantizedFormat::q8_symmetric);if(!compressed)return 1;auto restored=dequantize(*compressed);if(!restored)return 1;
    auto bias_layout=reshape(next_bias->layout(),{1});if(!bias_layout)return 1;
    auto bundle=write_gguf("cx",{{"linear.weight",restored->view()},{"linear.bias",{*bias_layout,next_bias->view().storage}}});if(!bundle){std::cerr<<bundle.error().message<<'\n';return 1;}
    const auto bundle_bytes=bundle->size();auto directory=gguf::read(bundle->bytes());if(!directory)return 1;
    auto loaded=gguf::load_tensor(*directory,bundle->bytes(),"linear.weight");auto loaded_bias=gguf::load_tensor(*directory,bundle->bytes(),"linear.bias");if(!loaded||!loaded_bias)return 1;bundle->clear();
    auto scalar_bias=reshape(loaded_bias->layout(),{});if(!scalar_bias)return 1;
    auto weighted=matmul(features->view(),loaded->view());if(!weighted)return 1;
    auto inferred=binary(BinaryOp::add,weighted->view(),TensorView{*scalar_bias,loaded_bias->view().storage});if(!inferred)return 1;auto first=read_f32(inferred->view(),Shape{0,0});if(!first)return 1;
    std::cout<<"one CPU gradient step after "+std::to_string(accumulated.microbatches())+" microbatches, "<<compressed->bytes.size()<<" CX Q8 bytes, "<<bundle_bytes<<" GGUF bytes, prediction "<<*first<<'\n';return 0;
}
