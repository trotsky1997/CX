#include <cx/tensor/cuda_quantized_q4_matmul.hpp>
#include <cassert>
#include <cx/tensor/ops.hpp>
#include <array>
#include <cmath>
using namespace cx::tensor;
int main(){
    auto count=cuda_device_count();if(!count||!*count)return 0;
    auto input=full({1,32},1.0f),weight=full({2,32},2.0f);
    assert(input&&weight);
    auto q8=quantize_q8_0(weight->view()),q4=quantize_q4_0(weight->view());
    auto stream=CudaStream::create(0);assert(q8&&q4&&stream);
    auto a=cuda_quantized_q8_matmul(input->view(),q8->shape,q8->bytes,0,*stream);
    auto b=cuda_quantized_q4_matmul(input->view(),q4->shape,q4->bytes,0,*stream);
    assert(a&&b);
    auto ah=a->download(),bh=b->download();assert(ah&&bh);
    const std::array<std::size_t,2> i{0,0};
    assert(std::abs(*read_f32(ah->view(),i)-64.0f)<1.0f);
    assert(std::abs(*read_f32(bh->view(),i)-64.0f)<1.0f);
}
