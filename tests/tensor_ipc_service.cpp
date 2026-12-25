// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/ipc_service.hpp>

#include <cassert>
#include <cstdio>
#include <string_view>
#include <cmath>
#include <cstddef>
#include <span>
#include <chrono>
#include <filesystem>
#include <random>
#include <thread>
#include <stop_token>
#include <utility>
#include <variant>

namespace {
namespace ti = cx::tensor::ipc;
namespace wire = cx::ipc;
namespace tensor = cx::tensor;
namespace codec = cx::tensor::capnp;

cx::tensor::Tensor make_input() {
    auto input = tensor::Tensor::allocate(tensor::DType::f32, {2, 2});
    assert(input);
    for (std::size_t i = 0; i < 2; ++i) {
        for (std::size_t j = 0; j < 2; ++j) {
            auto written = tensor::write_f32(input->view(), tensor::Shape{i, j},
                                             static_cast<float>(j * 2));
            assert(written);
        }
    }
    return std::move(*input);
}

wire::Frame make_request(std::uint64_t id) {
    auto input = make_input();
    auto encoded = codec::encode_payload(input.view());
    assert(encoded);
    return {wire::FrameKind::request, wire::PayloadFormat::capnp, id, std::move(*encoded)};
}

void expect_remote_fault(const wire::Frame& response, std::uint64_t id, ti::Fault fault) {
    assert(response.kind == wire::FrameKind::error);
    assert(response.id == id);
    assert(response.format == wire::PayloadFormat::bytes);
    auto accepted = ti::accept_tensor_response(response, id);
    assert(!accepted);
    const auto* remote = std::get_if<ti::RemoteFault>(&accepted.error());
    assert(remote && remote->code == fault);
}

void activation_round_trip() {
    ti::TensorService service{tensor::ActivationOp::sigmoid};
    auto request = make_request(42);
    auto response = ti::dispatch_tensor_frame(request, service);
    assert(response);
    assert(response->kind == wire::FrameKind::response);
    assert(response->format == wire::PayloadFormat::capnp);
    assert(response->id == 42);
    auto result = ti::accept_tensor_response(*response, 42);
    assert(result);
    assert((result->shape() == tensor::Shape{2, 2}));
    auto zero = tensor::read_f32(result->view(), tensor::Shape{0, 0});
    auto two = tensor::read_f32(result->view(), tensor::Shape{1, 1});
    assert(zero && std::abs(*zero - 0.5f) < 1e-6f);
    assert(two && std::abs(*two - 1.0f / (1.0f + std::exp(-2.0f))) < 1e-6f);
}

void softmax_round_trip() {
    ti::TensorService service{ti::SoftmaxAxis{1}};
    auto request = make_request(7);
    auto response = ti::dispatch_tensor_frame(request, service);
    assert(response);
    auto result = ti::accept_tensor_response(*response, 7);
    assert(result);
    auto a = tensor::read_f32(result->view(), tensor::Shape{0, 0});
    auto b = tensor::read_f32(result->view(), tensor::Shape{0, 1});
    assert(a && b);
    assert(std::abs(*a + *b - 1.0f) < 1e-6f);
    assert(std::abs(*b - 1.0f / (1.0f + std::exp(-2.0f))) < 1e-6f);
}

void scalar_reduction() {
    auto request = make_request(101);
    struct Case {
        tensor::ReduceOp op;
        float expected;
    };
    const Case cases[] = {
        {tensor::ReduceOp::sum, 4.0f},
        {tensor::ReduceOp::mean, 1.0f},
        {tensor::ReduceOp::maximum, 2.0f},
        {tensor::ReduceOp::minimum, 0.0f}
    };
    for (const auto& item : cases) {
        ti::TensorService service{ti::Reduction{item.op}};
        auto response = ti::dispatch_tensor_frame(request, service);
        assert(response);
        assert(response->kind == wire::FrameKind::response);
        assert(response->format == wire::PayloadFormat::capnp);
        assert(response->id == 101);
        auto result = ti::accept_tensor_response(*response, 101);
        assert(result && result->dtype() == tensor::DType::f32);
        assert(result->shape() == tensor::Shape{});
        auto value = tensor::read_f32(result->view(), tensor::Shape{});
        assert(value && std::abs(*value - item.expected) < 1e-6f);
    }
}

void axis_reduction() {
    ti::TensorService service{ti::Reduction{tensor::ReduceOp::mean, 1}};
    auto request = make_request(102);
    auto response = ti::dispatch_tensor_frame(request, service);
    assert(response);
    auto result = ti::accept_tensor_response(*response, 102);
    assert(result && result->dtype() == tensor::DType::f32);
    assert((result->shape() == tensor::Shape{2}));
    for (std::size_t i = 0; i < 2; ++i) {
        auto value = tensor::read_f32(result->view(), tensor::Shape{i});
        assert(value && std::abs(*value - 1.0f) < 1e-6f);
    }
}

void reduction_keep_dims() {
    auto request = make_request(103);
    ti::TensorService axis_service{ti::Reduction{tensor::ReduceOp::sum, 0, true}};
    auto response = ti::dispatch_tensor_frame(request, axis_service);
    assert(response);
    auto result = ti::accept_tensor_response(*response, 103);
    assert(result);
    assert((result->shape() == tensor::Shape{1, 2}));
    auto a = tensor::read_f32(result->view(), tensor::Shape{0, 0});
    auto b = tensor::read_f32(result->view(), tensor::Shape{0, 1});
    assert(a && std::abs(*a) < 1e-6f);
    assert(b && std::abs(*b - 4.0f) < 1e-6f);

    ti::TensorService whole_service{ti::Reduction{tensor::ReduceOp::sum, std::nullopt, true}};
    response = ti::dispatch_tensor_frame(request, whole_service);
    assert(response);
    result = ti::accept_tensor_response(*response, 103);
    assert(result);
    assert((result->shape() == tensor::Shape{1, 1}));
    auto value = tensor::read_f32(result->view(), tensor::Shape{0, 0});
    assert(value && std::abs(*value - 4.0f) < 1e-6f);
}

void reduction_failure() {
    auto request = make_request(104);
    ti::TensorService axis_service{ti::Reduction{tensor::ReduceOp::mean, 2}};
    auto response = ti::dispatch_tensor_frame(request, axis_service);
    assert(response);
    expect_remote_fault(*response, 104, ti::Fault::operation_failed);

    ti::TensorService invalid_op{ti::Reduction{static_cast<tensor::ReduceOp>(-1)}};
    response = ti::dispatch_tensor_frame(request, invalid_op);
    assert(response);
    expect_remote_fault(*response, 104, ti::Fault::operation_failed);
}

void identity_and_kind() {
    ti::TensorService service{tensor::ActivationOp::tanh};
    auto request = make_request(0);
    auto invalid = ti::dispatch_tensor_frame(request, service);
    assert(!invalid);
    assert(std::get<ti::Fault>(invalid.error()) == ti::Fault::invalid_id);
    request.id = 12;
    request.kind = wire::FrameKind::notification;
    invalid = ti::dispatch_tensor_frame(request, service);
    assert(!invalid);
    assert(std::get<ti::Fault>(invalid.error()) == ti::Fault::wrong_kind);
    request.kind = wire::FrameKind::request;
    auto response = ti::dispatch_tensor_frame(request, service);
    assert(response);
    auto wrong_id = ti::accept_tensor_response(*response, 13);
    assert(!wrong_id);
    assert(std::get<ti::Fault>(wrong_id.error()) == ti::Fault::wrong_id);
    auto zero_id = ti::accept_tensor_response(*response, 0);
    assert(!zero_id);
    assert(std::get<ti::Fault>(zero_id.error()) == ti::Fault::invalid_id);
    response->kind = wire::FrameKind::request;
    auto wrong_kind = ti::accept_tensor_response(*response, 12);
    assert(!wrong_kind);
    assert(std::get<ti::Fault>(wrong_kind.error()) == ti::Fault::wrong_kind);
}

void malformed_and_budget() {
    ti::TensorService service{tensor::ActivationOp::sigmoid};
    auto request = make_request(25);
    request.format = wire::PayloadFormat::json;
    auto wrong_format = ti::dispatch_tensor_frame(request, service);
    assert(wrong_format);
    expect_remote_fault(*wrong_format, 25, ti::Fault::wrong_format);
    request.format = wire::PayloadFormat::capnp;
    ti::ServiceOptions options;
    options.frames.max_payload = request.payload.size() - 1;
    auto oversized = ti::dispatch_tensor_frame(request, service, options);
    assert(oversized);
    expect_remote_fault(*oversized, 25, ti::Fault::payload_limit);
    options = {};
    options.payload.max_rank = 1;
    auto rank = ti::dispatch_tensor_frame(request, service, options);
    assert(rank);
    expect_remote_fault(*rank, 25, ti::Fault::invalid_payload);
    request.payload = cx::Buffer::copy(request.payload.bytes().first(3));
    auto malformed = ti::dispatch_tensor_frame(request, service);
    assert(malformed);
    expect_remote_fault(*malformed, 25, ti::Fault::invalid_payload);
    std::stop_source stop;
    stop.request_stop();
    auto cancelled = ti::dispatch_tensor_frame(request, service, {}, stop.get_token());
    assert(cancelled);
    expect_remote_fault(*cancelled, 25, ti::Fault::cancelled);
}

void operation_failure() {
    ti::TensorService service{ti::SoftmaxAxis{9}};
    auto request = make_request(91);
    auto response = ti::dispatch_tensor_frame(request, service);
    assert(response);
    expect_remote_fault(*response, 91, ti::Fault::operation_failed);
}

void local_tensor_round_trip(ti::TensorService service, std::uint64_t id,
    const tensor::Shape& expected_shape, std::span<const float> expected) {
    using namespace std::chrono_literals;
    std::random_device random;
    const auto name=std::string("cx-tensor-reduce-")+std::to_string(random())+"-"+std::to_string(random());
#ifdef _WIN32
    auto endpoint=wire::Endpoint::named_pipe(name);
#else
    const auto local=std::filesystem::absolute(std::filesystem::temp_directory_path()/(name+".sock"));
    auto endpoint=wire::Endpoint::unix_socket(local.string());
#endif
    assert(endpoint);
    auto listener=wire::Listener::listen(*endpoint,wire::ListenOptions{16,true});
    if(!listener)std::fprintf(stderr,"local listener: %s: %s (native %d)\n", listener.error().operation.c_str(), listener.error().message.c_str(),listener.error().native_code);
    assert(listener);
    auto client=wire::Connection::connect(*endpoint,wire::ConnectOptions{2s,true});
    assert(client);
    auto server=listener->accept();
    assert(server);
    bool served=false;
    ti::ServiceOptions options;
    options.timeout=2s;
    std::jthread worker([connection=std::move(*server),&served,options,service](std::stop_token stop) mutable {
        wire::MessageStream stream(std::move(connection));
        served=ti::serve_tensor_once(stream,service,options,stop).has_value();
    });
    wire::MessageStream stream(std::move(*client));
    auto owner=tensor::Tensor::zeros(tensor::DType::f32,{2,4});assert(owner);
    for(std::size_t i=0;i<2;++i) {
        assert(tensor::write_f32(owner->view(),tensor::Shape{i,1},99));
        assert(tensor::write_f32(owner->view(),tensor::Shape{i,2},2));
        assert(tensor::write_f32(owner->view(),tensor::Shape{i,3},99));
    }
    tensor::TensorView input=owner->view();input.layout.shape[1]=2;input.layout.strides[1]*=2;
    auto output=ti::call_tensor_once(stream,id,input,options);
    worker.join();
    assert(served && output && output->shape()==expected_shape);
    assert(output->view().storage.data()!=input.storage.data());
    assert(tensor::write_f32(owner->view(),tensor::Shape{0,2},99));
    for(std::size_t i=0;i<expected.size();++i) {
        const auto index=tensor::index_from_linear(expected_shape,i);
        const auto value=tensor::read_f32(output->view(),index);
        assert(value&&std::abs(*value-expected[i])<1e-6f);
    }
}

void local_reduction_round_trip() {
    const float scalar[]{4};
    local_tensor_round_trip(ti::TensorService{ti::Reduction{tensor::ReduceOp::sum}},913,{},scalar);
    const float rows[]{2,2};
    local_tensor_round_trip(ti::TensorService{ti::Reduction{tensor::ReduceOp::sum,1,true}},914,{2,1},rows);
    const float q=1.f/(1.f+std::exp(-2.f));
    const float activation[]{.5f,q,.5f,q},softmax[]{1-q,q,1-q,q};
    local_tensor_round_trip(ti::TensorService{tensor::ActivationOp::sigmoid},915,{2,2},activation);
    local_tensor_round_trip(ti::TensorService{ti::SoftmaxAxis{1}},916,{2,2},softmax);
    std::puts("instrumentation: actual local TensorIPC scalar/axis keepdims reduction, activation/softmax, strided input and owning correlated response");
}

void malformed_error() {
    const std::byte invalid[]{std::byte{255}};
    wire::Frame response{wire::FrameKind::error, wire::PayloadFormat::bytes, 2,
                         cx::Buffer::copy(std::span<const std::byte>{invalid})};
    auto result = ti::accept_tensor_response(response, 2);
    assert(!result);
    assert(std::get<ti::Fault>(result.error()) == ti::Fault::wrong_format);
}
void dispatch_strided_owner() {
    auto owner=tensor::Tensor::zeros(tensor::DType::f32,{2,4});assert(owner);
    assert(tensor::write_f32(owner->view(),tensor::Shape{0,2},2));
    assert(tensor::write_f32(owner->view(),tensor::Shape{1,2},4));
    tensor::TensorView input=owner->view();input.layout.shape[1]=2;input.layout.strides[1]*=2;
    auto encoded=codec::encode_payload(input);assert(encoded);
    wire::Frame request{wire::FrameKind::request,wire::PayloadFormat::capnp,917,std::move(*encoded)};
    ti::TensorService service{ti::Reduction{tensor::ReduceOp::sum,1,true}};
    auto response=ti::dispatch_tensor_frame(request,service);assert(response&&response->id==917);
    auto output=ti::accept_tensor_response(*response,917);
    assert(output&&output->shape()==(tensor::Shape{2,1}));
    request.payload.clear();response->payload.clear();
    assert(tensor::write_f32(owner->view(),tensor::Shape{0,2},99));
    assert(*tensor::read_f32(output->view(),tensor::Shape{0,0})==2);
    assert(*tensor::read_f32(output->view(),tensor::Shape{1,0})==4);
    std::puts("instrumentation: actual strided Capnp payload direct dispatch/correlated response decode owns result after payload/source release");
}
} // namespace

int main(int argc,char** argv) {
    activation_round_trip();
    softmax_round_trip();
    scalar_reduction();
    axis_reduction();
    reduction_keep_dims();
    reduction_failure();
    identity_and_kind();
    malformed_and_budget();
    operation_failure();
    malformed_error();
    dispatch_strided_owner();
    if(argc==2&&std::string_view(argv[1])=="--dispatch-only")return 0;
    local_reduction_round_trip();
}
