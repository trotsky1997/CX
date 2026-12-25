#include <cx/tensor/cuda_quantized_q4_matmul.hpp>
#include <cassert>
#include <cx/tensor/ops.hpp>
#include <array>
#include <cmath>
using namespace cx::tensor;
int main(){
    auto count=cuda_device_count();if(!count)return 1;if(!*count)return 77;
    auto input=full({1,32},1.0f),weight=full({2,32},2.0f);
    assert(input&&weight);
    auto q8=quantize_q8_0(weight->view()),q4=quantize_q4_0(weight->view());
    auto stream=CudaStream::create(0);assert(q8&&q4&&stream);
    auto a=cuda_quantized_q8_matmul(input->view(),q8->shape,q8->bytes,0,*stream);
    auto b=cuda_quantized_q4_matmul(input->view(),q4->shape,q4->bytes,0,*stream);
    assert(a&&b);
    auto event=CudaEvent::create(0);assert(event&&event->record(*stream)&&event->synchronize());
    assert(event->query().value());
    for(auto quant:{&*q8,&*q4}){
        bool eight=quant==&*q8;auto malformed=quant->bytes;
        malformed[(eight?34:18)+1]=0x7e;
        auto invalid=eight?cuda_quantized_q8_matmul(input->view(),quant->shape,malformed,0,*stream)
                          :cuda_quantized_q4_matmul(input->view(),quant->shape,malformed,0,*stream);
        assert(!invalid&&invalid.error().code==ErrorCode::invalid_data);
    }
    auto ah=a->download(),bh=b->download();assert(ah&&bh);
    for(std::size_t row=0;row<2;++row){
    const std::array<std::size_t,2> i{0,row};
    assert(std::abs(*read_f32(ah->view(),i)-64.0f)<1.0f);
    assert(std::abs(*read_f32(bh->view(),i)-64.0f)<1.0f);
    }
}
