#include "tensor_test.hpp"
#include <cx/tensor/autograd.hpp>
#include <array>
#include <limits>
#include <cmath>
using namespace cx::tensor;
static void test_seeded_vjp() {
    Graph graph;
    auto x = graph.input(DType::f32, {2,1}), y = graph.input(DType::f32, {1,3});
    REQUIRE(x && y);
    auto product = graph.operation(GraphOp::mul, std::array{*x,*y});
    REQUIRE(product);
    auto xv = tensor_test::make({2,1}, {1,2});
    auto yv = tensor_test::make({1,3}, {10,20,30});
    const std::array bindings{InputBinding{*x,xv.view()}, InputBinding{*y,yv.view()}};

    // Transposed seed view has logical 2x3 rows {1,2,3} and {4,5,6}.
    auto owner = tensor_test::make({3,2}, {1,4,2,5,3,6});
    auto layout = transpose(owner.layout(), std::array<std::size_t,2>{1,0});
    REQUIRE(layout);
    TensorView seed{*layout, owner.view().storage};
    std::array wrt{*x,*y,*product,*x};
    auto grads = differentiate_seeded(graph, bindings, *product, seed, wrt);
    REQUIRE(grads && grads->size() == 4);
    REQUIRE(tensor_test::at((*grads)[0].view(), {0,0}) == 140);
    REQUIRE(tensor_test::at((*grads)[0].view(), {1,0}) == 320);
    REQUIRE(tensor_test::at((*grads)[1].view(), {0,0}) == 9);
    REQUIRE(tensor_test::at((*grads)[1].view(), {0,1}) == 12);
    REQUIRE(tensor_test::at((*grads)[1].view(), {0,2}) == 15);
    REQUIRE(tensor_test::at((*grads)[2].view(), {1,2}) == 6);
    REQUIRE(write_f32(owner.view(), Shape{2,1}, 999));
    REQUIRE(tensor_test::at((*grads)[2].view(), {1,2}) == 6);
    REQUIRE(write_f32((*grads)[0].view(), Shape{0,0}, 0));
    REQUIRE(tensor_test::at((*grads)[3].view(), {0,0}) == 140);

    auto invalid = differentiate_seeded(graph, bindings, *product, xv.view(), wrt);
    REQUIRE(!invalid && invalid.error().code == ErrorCode::incompatible_shape);
    auto integers = Tensor::allocate(DType::i32, {2,3});
    REQUIRE(integers);
    auto wrong_type = differentiate_seeded(graph, bindings, *product, integers->view(), wrt);
    REQUIRE(!wrong_type && wrong_type.error().code == ErrorCode::dtype);
    TensorView short_seed{*layout, owner.view().storage.first(1)};
    REQUIRE(!differentiate_seeded(graph, bindings, *product, short_seed, wrt));
    REQUIRE(!differentiate(graph, bindings, *product, wrt));
    std::stop_source cancelled;
    cancelled.request_stop();
    auto stopped = differentiate_seeded(graph, bindings, *product, seed, wrt, cancelled.get_token());
    REQUIRE(!stopped && stopped.error().code == ErrorCode::cancelled);
}

static void test_broadcast_maximum() {
    Graph graph;
    auto x = graph.input(DType::f32, {2,1}), y = graph.input(DType::f32, {1,3});
    REQUIRE(x && y);
    auto bad = graph.input(DType::f32, {3,3});
    REQUIRE(bad);
    const auto before = graph.nodes().size();
    auto invalid = graph.operation(GraphOp::maximum, std::array{*x,*bad});
    REQUIRE(!invalid && graph.nodes().size() == before);
    auto z = graph.operation(GraphOp::maximum, std::array{*x,*y});
    REQUIRE(z && graph.nodes()[*z].shape == Shape({2,3}));
    auto xv = tensor_test::make({2,1}, {1,3});
    auto yv = tensor_test::make({1,3}, {1,2,3});
    auto seed = tensor_test::make({2,3}, {2,4,6,8,10,12});
    const std::array bindings{InputBinding{*x,xv.view()}, InputBinding{*y,yv.view()}};
    auto values = graph.execute(bindings, std::array{*z});
    REQUIRE(values);
    REQUIRE(tensor_test::at((*values)[0].view(), {0,0}) == 1);
    REQUIRE(tensor_test::at((*values)[0].view(), {0,1}) == 2);
    REQUIRE(tensor_test::at((*values)[0].view(), {1,0}) == 3);
    auto gradients = differentiate_seeded(graph, bindings, *z, seed.view(), std::array{*x,*y});
    REQUIRE(gradients);
    REQUIRE(tensor_test::at((*gradients)[0].view(), {0,0}) == 1);
    REQUIRE(tensor_test::at((*gradients)[0].view(), {1,0}) == 24);
    REQUIRE(tensor_test::at((*gradients)[1].view(), {0,0}) == 1);
    REQUIRE(tensor_test::at((*gradients)[1].view(), {0,1}) == 4);
    REQUIRE(tensor_test::at((*gradients)[1].view(), {0,2}) == 12);

    Graph shared;
    auto a = shared.input(DType::f32, {2});
    REQUIRE(a);
    auto same = shared.operation(GraphOp::maximum, std::array{*a,*a});
    REQUIRE(same);
    auto owner = tensor_test::make({2}, {4,5});
    auto upstream = tensor_test::make({2}, {2,-4});
    const std::array shared_bindings{InputBinding{*a,owner.view()}};
    auto combined = differentiate_seeded(shared, shared_bindings, *same, upstream.view(), std::array{*a});
    REQUIRE(combined);
    REQUIRE(tensor_test::at((*combined)[0].view(), {0}) == 2);
    REQUIRE(tensor_test::at((*combined)[0].view(), {1}) == -4);

    REQUIRE(write_f32(xv.view(), Shape{0,0}, std::numeric_limits<float>::quiet_NaN()));
    auto nan_gradient = differentiate_seeded(graph, bindings, *z, seed.view(), std::array{*x,*y});
    REQUIRE(nan_gradient);
    REQUIRE(std::isnan(tensor_test::at((*nan_gradient)[0].view(), {0,0})));
    REQUIRE(std::isnan(tensor_test::at((*nan_gradient)[1].view(), {0,0})));
}

static void test_broadcast_minimum() {
    Graph graph;
    auto x = graph.input(DType::f32, {2,1}), y = graph.input(DType::f32, {1,3});
    REQUIRE(x && y);
    auto z = graph.operation(GraphOp::minimum, std::array{*x,*y});
    REQUIRE(z && graph.nodes()[*z].shape == Shape({2,3}));
    auto xv = tensor_test::make({2,1}, {1,3});
    auto yv = tensor_test::make({1,3}, {1,2,3});
    auto seed = tensor_test::make({2,3}, {2,4,6,8,10,12});
    const std::array bindings{InputBinding{*x,xv.view()}, InputBinding{*y,yv.view()}};
    auto output = graph.execute(bindings, std::array{*z});
    REQUIRE(output);
    REQUIRE(tensor_test::at((*output)[0].view(), {0,0}) == 1);
    REQUIRE(tensor_test::at((*output)[0].view(), {0,2}) == 1);
    REQUIRE(tensor_test::at((*output)[0].view(), {1,0}) == 1);
    REQUIRE(tensor_test::at((*output)[0].view(), {1,2}) == 3);
    auto gradients = differentiate_seeded(graph, bindings, *z, seed.view(), std::array{*x,*y});
    REQUIRE(gradients);
    REQUIRE(tensor_test::at((*gradients)[0].view(), {0,0}) == 11);
    REQUIRE(tensor_test::at((*gradients)[0].view(), {1,0}) == 6);
    REQUIRE(tensor_test::at((*gradients)[1].view(), {0,0}) == 9);
    REQUIRE(tensor_test::at((*gradients)[1].view(), {0,1}) == 10);
    REQUIRE(tensor_test::at((*gradients)[1].view(), {0,2}) == 6);

    auto same = graph.operation(GraphOp::minimum, std::array{*x,*x});
    REQUIRE(same);
    auto upstream = tensor_test::make({2,1}, {2,-4});
    auto combined = differentiate_seeded(graph, bindings, *same, upstream.view(), std::array{*x});
    REQUIRE(combined);
    REQUIRE(tensor_test::at((*combined)[0].view(), {0,0}) == 2);
    REQUIRE(tensor_test::at((*combined)[0].view(), {1,0}) == -4);

    REQUIRE(write_f32(yv.view(), Shape{0,1}, std::numeric_limits<float>::quiet_NaN()));
    auto nan_gradient = differentiate_seeded(graph, bindings, *z, seed.view(), std::array{*x,*y});
    REQUIRE(nan_gradient);
    REQUIRE(std::isnan(tensor_test::at((*nan_gradient)[0].view(), {0,0})));
    REQUIRE(std::isnan(tensor_test::at((*nan_gradient)[1].view(), {0,1})));
}

int main(){test_seeded_vjp();test_broadcast_maximum();test_broadcast_minimum();Graph graph;auto x=graph.input(DType::f32,{2,1}),y=graph.input(DType::f32,{1,3}),dead=graph.input(DType::f32,{2});REQUIRE(x);REQUIRE(y);REQUIRE(dead);auto product=graph.operation(GraphOp::mul,std::array{*x,*y});REQUIRE(product);auto loss=graph.operation(GraphOp::sum,std::array{*product});REQUIRE(loss);
    auto xv=tensor_test::make({2,1},{1,2}),yv=tensor_test::make({1,3},{10,20,30});const std::array bindings{InputBinding{*x,xv.view()},InputBinding{*y,yv.view()}};
    auto gradients=differentiate(graph,bindings,*loss,std::array{*x,*y,*dead,*x});REQUIRE(gradients);REQUIRE(tensor_test::at((*gradients)[0].view(),{0,0})==60);REQUIRE(tensor_test::at((*gradients)[1].view(),{0,2})==3);REQUIRE(tensor_test::at((*gradients)[2].view(),{1})==0);
    REQUIRE(write_f32((*gradients)[0].view(),Shape{0,0},0));REQUIRE(tensor_test::at((*gradients)[3].view(),{0,0})==60);
    Graph squared;auto v=squared.input(DType::f32,{2});REQUIRE(v);auto square=squared.operation(GraphOp::mul,std::array{*v,*v});REQUIRE(square);auto total=squared.operation(GraphOp::sum,std::array{*square});REQUIRE(total);auto values=tensor_test::make({2},{1,2});auto derivative=differentiate(squared,std::array{InputBinding{*v,values.view()}},*total,std::array{*v});REQUIRE(derivative);REQUIRE(tensor_test::at((*derivative)[0].view(),{1})==4);
    Graph mm;auto a=mm.input(DType::f32,{2,2}),b=mm.input(DType::f32,{2,1});REQUIRE(a);REQUIRE(b);auto ab=mm.operation(GraphOp::matmul,std::array{*a,*b});REQUIRE(ab);auto sum=mm.operation(GraphOp::sum,std::array{*ab});REQUIRE(sum);auto av=tensor_test::make({2,2},{1,2,3,4}),bv=tensor_test::make({2,1},{3,4});auto backward=differentiate(mm,std::array{InputBinding{*a,av.view()},InputBinding{*b,bv.view()}},*sum,std::array{*a,*b});REQUIRE(backward);REQUIRE(tensor_test::at((*backward)[0].view(),{1,0})==3);REQUIRE(tensor_test::at((*backward)[0].view(),{0,1})==4);REQUIRE(tensor_test::at((*backward)[1].view(),{0,0})==4);REQUIRE(tensor_test::at((*backward)[1].view(),{1,0})==6);
    std::stop_source stopped;stopped.request_stop();REQUIRE(!differentiate(graph,bindings,*loss,std::array{*x},stopped.get_token()));
}
