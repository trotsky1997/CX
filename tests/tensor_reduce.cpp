#include "tensor_test.hpp"
#include <cx/tensor/reduce.hpp>
#include <cx/tensor/ops.hpp>
#include <array>
#include <limits>
using namespace cx::tensor;
static void extrema_signed_zero_probe() {
    const float nan=std::numeric_limits<float>::quiet_NaN();
    // Column-major physical storage, then transpose into four logical rows.
    auto input=tensor_test::make({2,4},{0,-0.0f,0,-0.0f,-0.0f,0,0,-0.0f});
    auto rotated=transpose(input.layout(),std::array<std::size_t,2>{1,0});
    REQUIRE(rotated && !is_contiguous(*rotated));
    auto minimum=reduce({*rotated,input.view().storage},ReduceOp::minimum,1);
    auto maximum=reduce({*rotated,input.view().storage},ReduceOp::maximum,1);
    REQUIRE(minimum && maximum);
    auto signs=[](TensorView t) {
        unsigned out=0;
        for(std::size_t i=0;i<4;++i) {
            const auto value=tensor_test::at(t,{i});
            REQUIRE(value==0);
            if(std::signbit(value)) out|=1u<<i;
        }
        return out;
    };
    // Both orders of mixed sign, followed by all positive / all negative.
    const auto lo=signs(minimum->view()),hi=signs(maximum->view());
    std::printf("TRACE extrema reduction signed_zero_masks min=%u max=%u\n",lo,hi);
    std::fflush(stdout);
    REQUIRE(lo==11u && hi==8u);
    auto lhs=tensor_test::make({4},{0,-0.0f,0,-0.0f});
    auto rhs=tensor_test::make({4},{-0.0f,0,0,-0.0f});
    auto bin_min=binary(BinaryOp::minimum,lhs.view(),rhs.view());
    auto bin_max=binary(BinaryOp::maximum,lhs.view(),rhs.view());
    REQUIRE(bin_min && bin_max);
    const auto blo=signs(bin_min->view()),bhi=signs(bin_max->view());
    std::printf("TRACE extrema binary signed_zero_masks min=%u max=%u\n",blo,bhi);
    std::fflush(stdout);
    REQUIRE(blo==11u && bhi==8u);
    // Actual owning result feeds the next native operation, which observes
    // the signed zero through reciprocal infinity.
    auto one=full({},1);REQUIRE(one);
    auto reciprocal=binary(BinaryOp::div,one->view(),bin_min->view());REQUIRE(reciprocal);
    REQUIRE(write_f32(lhs.view(),Shape{0},99));
    REQUIRE(write_f32(rhs.view(),Shape{0},99));
    REQUIRE(write_f32(input.view(),Shape{0,0},99));
    REQUIRE(signs(bin_min->view())==11u && signs(minimum->view())==11u);
    REQUIRE(std::isinf(tensor_test::at(reciprocal->view(),{0})) &&
            std::signbit(tensor_test::at(reciprocal->view(),{0})));
    REQUIRE(std::isinf(tensor_test::at(reciprocal->view(),{2})) &&
            !std::signbit(tensor_test::at(reciprocal->view(),{2})));
    auto n=tensor_test::make({2},{nan,0});
    auto nmin=reduce(n.view(),ReduceOp::minimum);REQUIRE(nmin&&std::isnan(tensor_test::at(nmin->view(),{})));
    auto nmax=binary(BinaryOp::maximum,n.view(),one->view());REQUIRE(nmax&&std::isnan(tensor_test::at(nmax->view(),{0})));
    std::puts("TRACE extrema reciprocal signed_infinity=2 owner_retained=1 nan_propagated=2");
}
int main(){extrema_signed_zero_probe();auto x=tensor_test::make({2,3},{1,2,3,4,5,6});auto rows=reduce(x.view(),ReduceOp::sum,1,true);REQUIRE(rows);REQUIRE(rows->shape()==Shape({2,1}));REQUIRE(tensor_test::at(rows->view(),{0,0})==6);REQUIRE(tensor_test::at(rows->view(),{1,0})==15);
    auto columns=reduce(x.view(),ReduceOp::mean,0);REQUIRE(columns);REQUIRE(columns->shape()==Shape({3}));REQUIRE(tensor_test::at(columns->view(),{2})==4.5f);
    auto all=reduce(x.view(),ReduceOp::sum);REQUIRE(all);REQUIRE(all->shape().empty());REQUIRE(tensor_test::at(all->view(),{})==21);
    auto kept=reduce(x.view(),ReduceOp::sum,std::nullopt,true);REQUIRE(kept);REQUIRE(kept->shape()==Shape({1,1}));
    auto transposed=transpose(x.layout(),std::array<std::size_t,2>{1,0});REQUIRE(transposed);auto strided=reduce({*transposed,x.view().storage},ReduceOp::sum,1);REQUIRE(strided);REQUIRE(tensor_test::at(strided->view(),{2})==9);
    auto empty=Tensor::allocate(DType::f32,{0,3});REQUIRE(empty);auto zero=reduce(empty->view(),ReduceOp::sum);REQUIRE(zero);REQUIRE(tensor_test::at(zero->view(),{})==0);REQUIRE(!reduce(empty->view(),ReduceOp::mean));auto no_groups=reduce(empty->view(),ReduceOp::mean,1);REQUIRE(no_groups);REQUIRE(no_groups->shape()==Shape({0}));
    auto nan=tensor_test::make({2},{1,std::numeric_limits<float>::quiet_NaN()});auto maximum=reduce(nan.view(),ReduceOp::maximum);REQUIRE(maximum);REQUIRE(std::isnan(tensor_test::at(maximum->view(),{})));REQUIRE(!reduce(x.view(),ReduceOp::sum,2));

    const float extreme=std::numeric_limits<float>::max(), inf=std::numeric_limits<float>::infinity();
    auto cancellation=tensor_test::make({2,3},{extreme,1,-extreme,-extreme,2,extreme});
    auto row_sum=reduce(cancellation.view(),ReduceOp::sum,1,true);
    auto row_mean=reduce(cancellation.view(),ReduceOp::mean,1);
    REQUIRE(row_sum&&row_mean);REQUIRE(row_sum->shape()==Shape({2,1}));
    REQUIRE(tensor_test::at(row_sum->view(),{0,0})==1&&tensor_test::at(row_sum->view(),{1,0})==2);
    REQUIRE(tensor_test::at(row_mean->view(),{0})==1.f/3&&tensor_test::at(row_mean->view(),{1})==2.f/3);
    auto total=reduce(cancellation.view(),ReduceOp::sum);REQUIRE(total&&tensor_test::at(total->view(),{})==3);
    auto infinities=tensor_test::make({3,3},{inf,1,2,-inf,1,2,inf,1,-inf});
    auto inf_sum=reduce(infinities.view(),ReduceOp::sum,1);auto inf_mean=reduce(infinities.view(),ReduceOp::mean,1);
    REQUIRE(inf_sum&&inf_mean);
    for(auto* result:{&*inf_sum,&*inf_mean}){
        REQUIRE(tensor_test::at(result->view(),{0})==inf);
        REQUIRE(tensor_test::at(result->view(),{1})==-inf);
        REQUIRE(std::isnan(tensor_test::at(result->view(),{2})));
    }
    // Instrument an actual multiply -> strided reduction -> broadcast multiply.
    // Observe materialized intermediate/output storage and retained values after input mutation.
    auto source=tensor_test::make({3,2},{extreme,-extreme,1,2,-extreme,extreme});
    auto axes=transpose(source.layout(),std::array<std::size_t,2>{1,0}); REQUIRE(axes);
    auto weights=tensor_test::make({1,3},{1,1,1});
    auto weighted=binary(BinaryOp::mul,{*axes,source.view().storage},weights.view()); REQUIRE(weighted);
    auto reduced=reduce(weighted->view(),ReduceOp::sum,1,true); REQUIRE(reduced);
    auto factors=tensor_test::make({1,2},{2,3});
    auto output=binary(BinaryOp::mul,reduced->view(),factors.view()); REQUIRE(output);
    REQUIRE(output->shape()==Shape({2,2}));
    REQUIRE(tensor_test::at(output->view(),{0,0})==2&&tensor_test::at(output->view(),{0,1})==3);
    REQUIRE(tensor_test::at(output->view(),{1,0})==4&&tensor_test::at(output->view(),{1,1})==6);
    REQUIRE(weighted->view().storage.data()!=source.view().storage.data());
    REQUIRE(reduced->view().storage.data()!=weighted->view().storage.data());
    REQUIRE(output->view().storage.data()!=reduced->view().storage.data());
    REQUIRE(write_f32(source.view(),std::array<std::size_t,2>{1,0},99));
    REQUIRE(write_f32(weighted->view(),std::array<std::size_t,2>{0,1},99));
    REQUIRE(write_f32(reduced->view(),std::array<std::size_t,2>{0,0},99));
    REQUIRE(tensor_test::at(output->view(),{0,1})==3);
    auto strided_precision=reduce({*axes,source.view().storage},ReduceOp::sum,1,true);
    REQUIRE(strided_precision&&tensor_test::at(strided_precision->view(),{0,0})==99);
    std::puts("instrumentation: CPU multiply/reduce/broadcast paths own independent storage, values survive mutations");
}
