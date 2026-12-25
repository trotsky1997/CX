#include "tensor_test.hpp"
#include <cx/tensor/rope.hpp>
#include <limits>
#include <array>
#include <cstdint>
using namespace cx::tensor;
int main(){auto input=tensor_test::make({2,3},{1,0,7,1,0,8});auto result=rope(input.view(),2,0,10000);REQUIRE(result);REQUIRE(tensor_test::at(result->view(),{0,0})==1);REQUIRE(tensor_test::at(result->view(),{0,1})==0);REQUIRE(tensor_test::near(tensor_test::at(result->view(),{1,0}),std::cos(1.0f)));REQUIRE(tensor_test::near(tensor_test::at(result->view(),{1,1}),std::sin(1.0f)));REQUIRE(tensor_test::at(result->view(),{1,2})==8);
    auto copy=rope(input.view(),0,0,10000);REQUIRE(copy);REQUIRE(tensor_test::at(copy->view(),{1,0})==1);auto batched=tensor_test::make({2,1,2},{1,0,0,1});auto shifted=rope(batched.view(),2,1,10000);REQUIRE(shifted);REQUIRE(tensor_test::near(tensor_test::at(shifted->view(),{1,0,0}),-std::sin(1.0f)));
    REQUIRE(!rope(input.view(),1,0,10000));REQUIRE(!rope(input.view(),4,0,10000));REQUIRE(!rope(input.view(),2,0,0));REQUIRE(!rope(input.view(),2,std::numeric_limits<std::size_t>::max(),10000));

    if constexpr(std::numeric_limits<std::size_t>::digits>53) {
        constexpr auto large=static_cast<std::size_t>(std::uint64_t{1}<<53);
        auto backing=tensor_test::make({2,6},{1,99,0,99,7,99,1,99,0,99,8,99});
        TensorView strided=backing.view();strided.layout.shape[1]=3;strided.layout.strides[1]*=2;
        if constexpr(std::numeric_limits<long double>::digits>53) {
            auto rotated=rope(strided,2,large,10000);REQUIRE(rotated);
            const auto x=tensor_test::at(rotated->view(),{0,0}),y=tensor_test::at(rotated->view(),{0,1});
            const auto x1=tensor_test::at(rotated->view(),{1,0}),y1=tensor_test::at(rotated->view(),{1,1});
            REQUIRE(tensor_test::near(x1,x*std::cos(1.f)-y*std::sin(1.f)));
            REQUIRE(tensor_test::near(y1,x*std::sin(1.f)+y*std::cos(1.f)));
            REQUIRE(std::abs(x-x1)+std::abs(y-y1)>.1f);
            // Actual RoPE -> transpose/VJP rotation on distinct neighboring
            // absolute positions; non-rotary tail and ownership preserved.
            auto recovered=rope_backward(rotated->view(),2,large,10000);REQUIRE(recovered);
            for(std::size_t row=0;row<2;++row) {
                REQUIRE(tensor_test::near(tensor_test::at(recovered->view(),{row,0}),1));
                REQUIRE(tensor_test::near(tensor_test::at(recovered->view(),{row,1}),0));
                REQUIRE(tensor_test::at(recovered->view(),{row,2})==7+row);
            }
            REQUIRE(rotated->view().storage.data()!=strided.storage.data());
            REQUIRE(write_f32(backing.view(),Shape{0,0},99));
            REQUIRE(tensor_test::at(recovered->view(),{0,2})==7);
            std::puts("instrumentation: actual strided RoPE adjacent positions 2^53/2^53+1 differ and inverse preserves values and owning tail");
        } else {
            auto rejected=rope(strided,2,large,10000);
            REQUIRE(!rejected&&rejected.error().code==ErrorCode::overflow);
        }
    }
}
