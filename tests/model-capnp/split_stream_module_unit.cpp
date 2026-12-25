// SPDX-License-Identifier: Apache-2.0
#include <cstdint>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
import cx.model.capnp.stream;

namespace cp=cx::model::capnp;
static void require(bool good,const char* reason){if(!good)throw std::runtime_error(reason);}
static auto frame(std::uint64_t value){
    cp::Builder builder;
    auto root=builder.root().init_struct({1,0});
    require(root&&root->set_scalar<std::uint64_t>(0,value),"ordinary native frame");
    auto result=builder.finish();require(bool(result),"owning frame");
    return std::move(*result);
}
static std::uint64_t value(const auto& bytes){
    auto reader=cp::Reader::parse(bytes);
    require(bool(reader),"actual Reader");
    auto root=reader->root().as_struct();
    require(bool(root),"actual struct");
    return root->template scalar<std::uint64_t>(0).value();
}
int main(){
    auto first=frame(123),second=frame(456);
    std::size_t transport_bytes=0,frames=0,owned=0,eof=0,partial=0;
    for(bool packed:{false,true}){
        std::ostringstream output(std::ios::binary);
        require(bool(cp::write_message(output,first.bytes(),packed)),"write first");
        require(bool(cp::write_message(output,second.bytes(),packed)),"write second");
        auto bytes=output.str();transport_bytes+=bytes.size();
        auto result=[&]{
            std::istringstream source(bytes,std::ios::binary);
            cp::StreamReader reader(source,packed);
            auto a=reader.next(),b=reader.next();
            require(a&&*a&&b&&*b&&value(**a)==123&&value(**b)==456,"actual two frames");
            auto end=reader.next(),again=reader.next();
            require(end&&!*end&&again&&!*again,"stable EOF");
            frames+=2;++eof;
            return std::move(**a);
        }();
        require(value(result)==123,"frame owns data beyond source");++owned;
        std::istringstream interrupted(bytes.substr(0,bytes.size()-1),std::ios::binary);
        cp::StreamReader reader(interrupted,packed);
        auto a=reader.next();
        require(a&&*a&&value(**a)==123,"first frame before interruption");
        auto error=reader.next(),again=reader.next();
        require(!error&&!again&&error.error().kind==again.error().kind,"stable terminal normal interruption");
        ++partial;
    }
    require(frames==4&&owned==2&&eof==2&&partial==2,"observations");
    std::cout<<"PASS split cx.model.capnp.stream workspace package module\n"
             <<"Observed transport_bytes="<<transport_bytes<<" frames="<<frames<<" owning_survivors="<<owned
             <<" clean_eof="<<eof<<" interrupted_final="<<partial<<"\n";
}
