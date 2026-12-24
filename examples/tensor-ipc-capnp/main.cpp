// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/ipc_service.hpp>
#include <iostream>
#include <string_view>

namespace tensor = cx::tensor;
namespace transport = cx::ipc;

int main(int argc,char** argv) {
    if(argc!=3) {
        std::cerr<<"usage: tensor-ipc-capnp serve|serve-sum|call local-endpoint\n";
        return 2;
    }
#ifdef _WIN32
    auto endpoint=transport::Endpoint::named_pipe(argv[2]);
#else
    auto endpoint=transport::Endpoint::unix_socket(argv[2]);
#endif
    if(!endpoint) return 2;
    std::string_view mode=argv[1];
    if(mode=="serve" || mode=="serve-sum") {
        auto listener=transport::Listener::listen(*endpoint);
        if(!listener) return 1;
        auto connection=listener->accept();
        if(!connection) return 1;
        transport::MessageStream stream(std::move(*connection));
        tensor::ipc::UnaryOperation operation=tensor::ActivationOp::sigmoid;
        if(mode=="serve-sum") operation=tensor::ipc::Reduction{tensor::ReduceOp::sum};
        tensor::ipc::TensorService service(std::move(operation));
        return tensor::ipc::serve_tensor_once(stream,service)?0:1;
    }
    if(mode=="call") {
        auto connection=transport::Connection::connect(*endpoint);
        if(!connection) return 1;
        auto values=tensor::Tensor::allocate(tensor::DType::f32,{3});
        if(!values) return 1;
        for(std::size_t i=0;i<3;++i)
            if(!tensor::write_f32(values->view(),tensor::Shape{i},static_cast<float>(i)-1.0f)) return 1;
        transport::MessageStream stream(std::move(*connection));
        auto result=tensor::ipc::call_tensor_once(stream,1,values->view());
        if(!result) return 1;
        if(result->shape().empty()) {
            auto value=tensor::read_f32(result->view(),tensor::Shape{});
            if(!value) return 1;
            std::cout<<*value<<'\n';
            return 0;
        }
        if(result->shape()!=tensor::Shape{3}) return 1;
        for(std::size_t i=0;i<3;++i) {
            auto value=tensor::read_f32(result->view(),tensor::Shape{i});
            if(!value) return 1;
            std::cout<<*value<<'\n';
        }
        return 0;
    }
    return 2;
}
