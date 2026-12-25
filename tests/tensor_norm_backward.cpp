#include <cx/tensor/norm_backward.hpp>
#include <cx/tensor/autograd.hpp>
#include <cx/tensor/nn.hpp>
#include <array>
#include <cassert>
#include <cmath>
#include <cstring>
#include <limits>
#include <vector>

using namespace cx::tensor;

namespace {
Tensor make_tensor(Shape shape, const std::vector<float>& values) {
    auto result = Tensor::allocate(DType::f32, std::move(shape));
    assert(result);
    auto view = result->view();
    for (std::size_t i = 0; i < values.size(); ++i)
        assert(write_f32(view,index_from_linear(view.shape(),i),values[i]));
    return std::move(*result);
}

float at(TensorView v,std::size_t i){auto r=read_f32(v,index_from_linear(v.shape(),i));assert(r);return *r;}
void close(float actual, float expected, float tolerance = 1e-5f) {
    assert(std::fabs(actual - expected) <= tolerance);
}
}

int main() {
    {
        auto x = make_tensor({2, 3}, {1, 2, 3, 2, 4, 6});
        auto dy = make_tensor({2, 3}, {1, 2, 3, -1, 0, 1});
        auto dx = layer_norm_backward(x.view(), dy.view(), 1, 1e-5f);
        assert(dx && dx->shape() == x.shape());
        auto v = dx->view();
        close(at(v, 0), -float(1e-5/std::pow(2.0/3+1e-5,1.5)), 1e-7f);
        close(at(v, 1), 0.0f, 1e-7f);
        close(at(v, 2), float(1e-5/std::pow(2.0/3+1e-5,1.5)), 1e-7f);
        close(at(v, 3), -float(1e-5/std::pow(8.0/3+1e-5,1.5)), 1e-7f);
        close(at(v, 4), 0.0f, 1e-7f);
        close(at(v, 5), float(1e-5/std::pow(8.0/3+1e-5,1.5)), 1e-7f);
    }
    {
        auto x = make_tensor({2, 2}, {1, 2, 3, 4});
        auto dy = make_tensor({2, 2}, {1, 1, 1, 1});
        auto dx = rms_norm_backward(x.view(), dy.view(), 0, 1e-4f);
        assert(dx && dx->shape() == x.shape());
        auto v = dx->view();
        close(at(v, 0), float((1-2.0/5.0001)/std::sqrt(5.0001)), 1e-6f);
        close(at(v, 1), float((1-6.0/10.0001)/std::sqrt(10.0001)), 1e-6f);
        close(at(v, 2), float((1-6.0/5.0001)/std::sqrt(5.0001)), 1e-6f);
        close(at(v, 3), float((1-12.0/10.0001)/std::sqrt(10.0001)), 1e-6f);
    }
    {
        // A non-contiguous last axis: padded row stride, with sentinel padding.
        const float raw[] = {1, 2, 99, 3, 4, 99};
        Layout layout{DType::f32, {2, 2}, {3*sizeof(float), sizeof(float)}, 0};
        TensorView x{layout, cx::Bytes(reinterpret_cast<const std::byte*>(raw), sizeof(raw))};
        auto dy = make_tensor({2, 2}, {1, -1, 2, -2});
        auto dx = layer_norm_backward(x, dy.view(), 1, 0.0f);
        assert(dx && dx->shape() == Shape({2, 2}));
        auto v = dx->view();
        close(at(v, 0), 0.0f);
        close(at(v, 1), 0.0f);
        close(at(v, 2), 0.0f);
        close(at(v, 3), 0.0f);
    }
    {
        auto x = make_tensor({2, 0, 3}, {});
        auto dy = make_tensor({2, 0, 3}, {});
        auto dx = rms_norm_backward(x.view(), dy.view(), 1, 1e-5f);
        assert(dx && dx->shape() == Shape({2, 0, 3}));
    }
    {
        auto x = make_tensor({2, 3}, {1, 2, 3, 4, 5, 6});
        auto dy = make_tensor({2, 2}, {1, 1, 1, 1});
        auto mismatch = layer_norm_backward(x.view(), dy.view(), 1, 1e-5f);
        assert(!mismatch && mismatch.error().code == ErrorCode::invalid_shape);
        auto bad_axis = rms_norm_backward(x.view(), x.view(), 2, 1e-5f);
        assert(!bad_axis && bad_axis.error().code == ErrorCode::invalid_axis);
        auto bad_epsilon = layer_norm_backward(x.view(), x.view(), 1,
                                                std::numeric_limits<float>::infinity());
        assert(!bad_epsilon && bad_epsilon.error().code == ErrorCode::invalid_data);
    }
    {
        auto x = make_tensor({1, 2}, {7, 7});
        auto dy = make_tensor({1, 2}, {3, -1});
        auto dx = layer_norm_backward(x.view(), dy.view(), 1, 0.0f);
        assert(dx);
        auto forward=layer_norm(x.view(),1,0);assert(forward);
        assert(std::isnan(at(forward->view(),0))&&std::isnan(at(forward->view(),1)));
        assert(std::isnan(at(dx->view(),0))&&std::isnan(at(dx->view(),1)));
    }
    {
        constexpr float scale=1073741824.f;
        auto x=make_tensor({3,2},{1,2,2,4,4,8});
        auto rms_seed=make_tensor({3,2},{scale,2*scale,2*scale,4*scale,4*scale,8*scale});
        auto ln_seed=make_tensor({3,2},{-4*scale,-4*scale,-scale,-scale,5*scale,5*scale});
        auto nr=rms_norm_backward(x.view(),rms_seed.view(),0,1e-20f);
        auto nl=layer_norm_backward(x.view(),ln_seed.view(),0,1e-20f);
        assert(nr&&nl);
        Graph graph;auto id=graph.input(DType::f32,{3,2});assert(id);
        GraphParameters p;p.axis=0;p.epsilon=1e-20f;
        auto r=graph.operation(GraphOp::rms_norm,std::array{*id},p);
        auto l=graph.operation(GraphOp::layer_norm,std::array{*id},p);assert(r&&l);
        const std::array bindings{InputBinding{*id,x.view()}};
        auto gr=differentiate_seeded(graph,bindings,*r,rms_seed.view(),std::array{*id});
        auto gl=differentiate_seeded(graph,bindings,*l,ln_seed.view(),std::array{*id});
        assert(gr&&gl);
        for(std::size_t i=0;i<6;++i){
            assert(std::abs(at(nr->view(),i))<1e-4f&&std::abs(at(nl->view(),i))<1e-4f);
            assert(at(nr->view(),i)==at(gr->front().view(),i));
            assert(at(nl->view(),i)==at(gl->front().view(),i));
        }
        std::stop_source stop;stop.request_stop();
        auto failed=layer_norm_backward(x.view(),ln_seed.view(),0,1e-20f,stop.get_token());
        assert(!failed&&failed.error().code==ErrorCode::cancelled);
    }
}
