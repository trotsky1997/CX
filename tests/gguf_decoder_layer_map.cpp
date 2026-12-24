// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/gguf_decoder_layer_map.hpp>
#include <cx/tensor/gguf_write.hpp>
#include "tensor_training_fixture.hpp"
#include <stop_token>
using namespace cx::tensor;
using namespace tensor_test;
int main(){
    GgufDecoderLayerNames names{"q","k","v","out","an","fn","gate","up","down"};
    GgufDecoderLayerOptions options;options.query_heads=2;options.kv_heads=1;options.depth=1;
    // The map outlives its source owners, encoded image and loader. Non-square
    // gate/down matrices distinguish GGML fastest-first and CPU row order.
    auto layer=[&]()->Result<GgufDecoderLayerMap>{
        auto q=fixture({2,2},{1,0,0,1});auto k=fixture({1,2},{1,0});auto v=fixture({1,2},{0,1});
        auto out=fixture({2,2},{1,0,0,1});auto an=fixture({2},{2,1});auto fn=fixture({2},{1,1});
        auto gate=fixture({3,2},{1,0,0,0,0,0});auto up=fixture({3,2},{0,1,0,0,0,0});
        auto down=fixture({2,3},{1,0,0,0,0,0});
        std::vector<NamedTensorView> views{{"q",q.view()},{"k",k.view()},{"v",v.view()},{"out",out.view()},
            {"an",an.view()},{"fn",fn.view()},{"gate",gate.view()},{"up",up.view()},{"down",down.view()}};
        auto image=write_gguf("test_decoder",views);require(bool(image),"GGUF image");
        auto loader=GgufModelLoader::from_image(image->bytes());require(bool(loader),"owning GGUF loader");
        auto missing=names;missing.down="missing";
        require(!GgufDecoderLayerMap::load(*loader,missing,options),"missing named projection");
        auto wrong=options;wrong.kv_heads=2;
        require(!GgufDecoderLayerMap::load(*loader,names,wrong),"incompatible explicit heads");
        auto duplicate=names;duplicate.up=duplicate.gate;
        require(!GgufDecoderLayerMap::load(*loader,duplicate,options),"duplicate projection name");
        return GgufDecoderLayerMap::load(*loader,names,options);
    }();
    require(bool(layer),"owning decoder map");
    require(layer->hidden_size()==2&&layer->intermediate_size()==3,"hidden/intermediate sizes");
    require(layer->architecture().architecture=="test_decoder","declared architecture");
    require(layer->gate().descriptor.dimensions==std::vector<std::uint64_t>({2,3}),"GGML descriptor order");
    auto input=fixture({1,1,2},{1,2});
    auto result=layer->forward(input.view());require(bool(result),"decoder forward after loader destruction");
    const float a=1/std::sqrt(2.5f+options.epsilon);
    const float y0=1+2*a,y1=2+2*a;
    const float b=1/std::sqrt((y0*y0+y1*y1)/2+options.epsilon);
    const float gate=y0*b;
    close(at(*result,0),y0+gate/(1+std::exp(-gate))*(y1*b),1e-4f);
    close(at(*result,1),y1,1e-4f);
    std::stop_source stop;stop.request_stop();
    auto cancelled=layer->forward(input.view(),stop.get_token());
    require(!cancelled&&cancelled.error().code==ErrorCode::cancelled,"decoder cancellation");
    auto wrong_input=fixture({1,1,1},{1});require(!layer->forward(wrong_input.view()),"hidden mismatch");
}
