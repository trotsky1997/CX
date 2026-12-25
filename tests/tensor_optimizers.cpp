// SPDX-License-Identifier: Apache-2.0
#include "cx/tensor/optimizers.hpp"

#include <cassert>
#include <cmath>
#include <limits>
#include <cstdio>

using namespace cx::tensor;

namespace {
Tensor make_tensor(Shape shape, std::initializer_list<float> values) {
    auto tensor = Tensor::zeros(DType::f32, std::move(shape));
    assert(tensor);
    std::size_t i = 0;
    for (float value : values) {
        auto status = write_f32(tensor->view(), index_from_linear(tensor->shape(), i++), value);
        assert(status);
    }
    return std::move(*tensor);
}

float at(TensorView tensor, std::size_t i) {
    auto value = read_f32(tensor, index_from_linear(tensor.shape(), i));
    assert(value);
    return *value;
}
}

int main() {
    auto parameters = make_tensor({2}, {1.0f, -2.0f});
    auto gradient = make_tensor({2}, {0.5f, -1.0f});
    auto momentum = MomentumSGD::create(parameters.view(), 0.1f, 0.5f);
    assert(momentum);
    auto first = momentum->step(parameters.view(), gradient.view());
    assert(first && momentum->step_count() == 1);
    assert(std::abs(at(first->view(), 0) - 0.95f) < 1e-6f);
    assert(std::abs(at(first->view(), 1) + 1.9f) < 1e-6f);
    auto gradient2 = make_tensor({2}, {1.0f, -0.5f});
    auto second = momentum->step(first->view(), gradient2.view());
    assert(second && momentum->step_count() == 2);
    assert(std::abs(at(momentum->velocity(), 0) - 1.25f) < 1e-6f);
    assert(std::abs(at(momentum->velocity(), 1) + 1.0f) < 1e-6f);

    auto bad_gradient = make_tensor({2}, {0.25f, std::numeric_limits<float>::infinity()});
    auto saved_velocity = at(momentum->velocity(), 0);
    auto failed_momentum = momentum->step(second->view(), bad_gradient.view());
    assert(!failed_momentum && momentum->step_count() == 2);
    assert(at(momentum->velocity(), 0) == saved_velocity);

    auto rms = RMSProp::create(parameters.view(), 0.1f, 0.5f, 1e-8f);
    assert(rms);
    auto rms_first = rms->step(parameters.view(), gradient.view());
    assert(rms_first && rms->step_count() == 1);
    assert(std::abs(at(rms->mean_square(), 0) - 0.125f) < 1e-6f);
    assert(std::abs(at(rms->mean_square(), 1) - 0.5f) < 1e-6f);
    auto rms_gradient2 = make_tensor({2}, {1.0f, 0.5f});
    auto rms_second = rms->step(rms_first->view(), rms_gradient2.view());
    assert(rms_second && rms->step_count() == 2);
    assert(std::abs(at(rms->mean_square(), 0) - 0.5625f) < 1e-6f);
    assert(std::abs(at(rms->mean_square(), 1) - 0.375f) < 1e-6f);

    auto saved_square = at(rms->mean_square(), 0);
    auto failed_rms = rms->step(rms_second->view(), bad_gradient.view());
    assert(!failed_rms && rms->step_count() == 2);
    assert(at(rms->mean_square(), 0) == saved_square);

    auto mismatch = make_tensor({1}, {1.0f});
    auto failed_shape = rms->step(mismatch.view(), mismatch.view());
    assert(!failed_shape && rms->step_count() == 2);
    assert(at(rms->mean_square(), 0) == saved_square);
    // Unit: a restored finite momentum buffer and coupled decay cancel,
    // leaving an actual residual gradient one, not rounded zero.
    const float hi=std::numeric_limits<float>::max();
    auto residual=MomentumSGD::from_state(make_tensor({1},{hi}),3,1,.5f,1);
    auto rp=make_tensor({1},{-.5f*hi}),rg=make_tensor({1},{1});
    auto step=residual->step(rp.view(),rg.view());
    assert(step&&residual->step_count()==4&&at(residual->velocity(),0)==1);
    auto zero=make_tensor({1},{0});
    auto resumed=residual->step(zero.view(),zero.view());
    assert(resumed&&at(resumed->view(),0)==-.5f&&residual->step_count()==5);
    // Real strided two-coordinate state, late nonfinite lane rollback,
    // then retry exactly once and confirm independently owned state.
    auto owner=make_tensor({4},{-.5f*hi,99,0,99});
    auto grad_owner=make_tensor({4},{1,99,std::numeric_limits<float>::infinity(),99});
    TensorView pv=owner.view(),gv=grad_owner.view();
    pv.layout.shape[0]=gv.layout.shape[0]=2;pv.layout.strides[0]*=2;gv.layout.strides[0]*=2;
    auto probe=MomentumSGD::from_state(make_tensor({2},{hi,0}),7,1,.5f,1);
    assert(probe);
    auto failed=probe->step(pv,gv);
    assert(!failed&&failed.error().code==ErrorCode::invalid_data&&probe->step_count()==7);
    assert(at(probe->velocity(),0)==hi&&at(probe->velocity(),1)==0);
    assert(write_f32(grad_owner.view(),Shape{2},2));
    auto retry=probe->step(pv,gv);
    assert(retry&&probe->step_count()==8);
    assert(at(probe->velocity(),0)==1&&at(probe->velocity(),1)==2);
    assert(at(retry->view(),1)==-2&&probe->velocity().storage.data()!=gv.storage.data());
    assert(write_f32(grad_owner.view(),Shape{0},99));
    assert(at(probe->velocity(),0)==1);
    std::puts("instrumentation: actual restored strided MomentumSGD late failure retains step/state; retry commits residual velocity and owning output once");
    return 0;
}
