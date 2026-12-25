// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_rpc_standard_stream.hpp>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <variant>
namespace standard=cx::model::capnp::rpc::standard;
static void require(bool good,const char* why){if(!good)throw std::runtime_error(why);}
int main(){
    std::istringstream unused_input;
    std::ostringstream output(std::ios::binary);
    standard::StandardStream sender(unused_input,output);
    require(bool(sender.send(standard::Message{standard::Bootstrap{17}})),"bootstrap frame");
    require(bool(sender.send(standard::Message{standard::Finish{17}})),"finish frame");
    require(bool(sender.send(standard::Message{standard::Release{42,3}})),"release frame");
    auto bytes=output.str();
    std::istringstream input(bytes,std::ios::binary);
    std::ostringstream unused_output;
    standard::StandardStream receiver(input,unused_output);
    auto first=receiver.next(),second=receiver.next(),third=receiver.next();
    require(first&&*first&&std::get<standard::Bootstrap>(**first).question==17,"bootstrap message");
    require(second&&*second&&std::get<standard::Finish>(**second).question==17,"finish message");
    require(third&&*third&&std::get<standard::Release>(**third).reference_count==3,"release count");
    auto end=receiver.next();
    require(end&&!*end,"clean local EOF");
    std::istringstream interrupted(bytes.substr(0,bytes.size()-1),std::ios::binary);
    standard::StandardStream partial(interrupted,unused_output);
    require(bool(partial.next())&&bool(partial.next())&&!partial.next(),"normal interrupted final frame");
    std::cout<<"PASS independent installed StandardRPC local stream\n"
             <<"Observed transport_bytes="<<bytes.size()<<" messages=3 bootstrap_question=17"
             <<" finish_question=17 release_count=3 clean_eof=1 interrupted_final=1\n";
}
