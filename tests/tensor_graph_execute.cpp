#include "tensor_test.hpp"
#include <cx/tensor/graph.hpp>
#include <array>
#include <stop_token>
#include <new>
#include <cstdlib>
#include <cx/tensor/ops.hpp>
#include <cx/tensor/reduce.hpp>
using namespace cx::tensor;

// Test-local allocation probe: the first exact tensor-byte allocation packs
// the input, and the second creates the independent result. Request stop
// during the final output allocation without sleep, threads or timing races.
namespace {
std::stop_source* allocation_stop = nullptr;
unsigned matching_allocations = 0;
constexpr std::size_t probe_bytes = 256*sizeof(float);
}
void* operator new(std::size_t size) {
    if (allocation_stop && size==probe_bytes && ++matching_allocations==2)
        allocation_stop->request_stop();
    if (auto ptr=std::malloc(size?size:1)) return ptr;
    throw std::bad_alloc();
}
void operator delete(void* ptr) noexcept { std::free(ptr); }
void operator delete(void* ptr,std::size_t) noexcept { std::free(ptr); }

static void publication_cancel() {
    Graph graph;
    auto input=graph.input(DType::f32,{256}); REQUIRE(input);
    auto value=Tensor::zeros(DType::f32,{256}); REQUIRE(value);
    REQUIRE(write_f32(value->view(),Shape{255},17));
    const std::array bindings{InputBinding{*input,value->view()}};
    std::stop_source cancellation;
    matching_allocations=0;
    allocation_stop=&cancellation;
    auto result=graph.execute(bindings,std::array{*input},cancellation.get_token());
    allocation_stop=nullptr;
    std::fprintf(stderr,"allocation probe count=%u stop=%d\n",matching_allocations,cancellation.stop_requested());
    REQUIRE(matching_allocations==2);
    REQUIRE(cancellation.stop_requested());
    REQUIRE(!result && result.error().code==ErrorCode::cancelled);
    // Cancelling publication leaves both source and graph reusable.
    REQUIRE(tensor_test::at(value->view(),{255})==17);
    auto ready=graph.execute(bindings,std::array{*input,*input}); REQUIRE(ready);
    REQUIRE(write_f32((*ready)[0].view(),Shape{255},9));
    REQUIRE(tensor_test::at((*ready)[1].view(),{255})==17);
    REQUIRE(write_f32(value->view(),Shape{255},25));
    REQUIRE(tensor_test::at((*ready)[1].view(),{255})==17);
}

int main(){Graph graph;auto input=graph.input(DType::f32,{2,2}),unused=graph.input(DType::f32,{10});REQUIRE(input);REQUIRE(unused);auto constant=graph.constant(tensor_test::make({}, {2}));REQUIRE(constant);auto product=graph.operation(GraphOp::mul,std::array{*input,*constant});REQUIRE(product);auto loss=graph.operation(GraphOp::sum,std::array{*product});REQUIRE(loss);
    auto owner=tensor_test::make({2,2},{1,2,3,4});auto layout=transpose(owner.layout(),std::array<std::size_t,2>{1,0});REQUIRE(layout);const std::array bindings{InputBinding{*input,{*layout,owner.view().storage}}};
    auto output=graph.execute(bindings,std::array{*product,*loss,*product});REQUIRE(output);REQUIRE(output->size()==3);REQUIRE(tensor_test::at((*output)[0].view(),{0,1})==6);REQUIRE(tensor_test::at((*output)[1].view(),{})==20);REQUIRE(write_f32((*output)[0].view(),Shape{0,0},99));REQUIRE(tensor_test::at((*output)[2].view(),{0,0})==2);
    REQUIRE(!graph.execute({},std::array{*loss}));REQUIRE(!graph.execute(std::array{bindings[0],bindings[0]},std::array{*loss}));REQUIRE(!graph.execute(bindings,std::array{NodeId{999}}));
    std::stop_source cancellation;cancellation.request_stop();
    auto stopped=graph.execute(bindings,std::array{*loss},cancellation.get_token());
    REQUIRE(!stopped && stopped.error().code==ErrorCode::cancelled);
    auto scalar=tensor_test::make({}, {2});
    auto eager=binary(BinaryOp::mul,bindings[0].value,scalar.view()); REQUIRE(eager);
    auto eager_loss=reduce(eager->view(),ReduceOp::sum); REQUIRE(eager_loss);
    REQUIRE(tensor_test::at(eager_loss->view(),{})==tensor_test::at((*output)[1].view(),{}));
    REQUIRE(write_f32(owner.view(),Shape{0,0},-10));
    REQUIRE(tensor_test::at((*output)[2].view(),{0,0})==2);
    publication_cancel();
}
