// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_bound_stream.hpp>
#include <cstdint>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace cp=cx::model::capnp;
struct Person {
    std::uint64_t id=42;
    std::string name;
    std::vector<std::string> email;
    static constexpr auto cx_capnp(){
        return cp::wire_schema({1,2},
            cp::scalar_field(0,0,cx::model::field<&Person::id>("id"),std::uint64_t{42}),
            cp::pointer_field(1,0,cx::model::field<&Person::name>("name").length(1,32)),
            cp::pointer_field(2,1,cx::model::field<&Person::email>("email").length(0,4)));
    }
    bool operator==(const Person&)const=default;
};
static void require(bool good,const char* why){if(!good)throw std::runtime_error(why);}
int main(){
    const Person person{42,"Ada",{"ada@example.test","ada@work.test"}};
    std::size_t total_bytes=0, complete=0, owned=0;
    for(bool packed:{false,true}){
        cp::CodecOptions codec;codec.packed=packed;
        std::ostringstream encoded(std::ios::binary);
        require(bool(cp::write_bound_message(encoded,person,codec)),"installed bound writer");
        auto before=encoded.str();
        require(!cp::write_bound_message(encoded,Person{0,"",{}},codec)&&encoded.str()==before,"normal validation leaves prior output");
        total_bytes+=before.size();
        auto result=[&]{
            std::istringstream data(before,std::ios::binary);
            cp::BoundStreamReader<Person> reader(data,codec);
            auto reply=reader.next();
            require(reply&&*reply&&**reply==person,"installed typed decode");
            auto eof=reader.next();
            require(eof&&!*eof&&reader.complete_frames()==1&&reader.decoded_models()==1,"installed stream counts");
            complete+=reader.complete_frames();
            return std::move(**reply);
        }();
        require(result==person,"owning result past input");
        ++owned;
    }
    std::cout<<"PASS installed independent CMake BoundStreams consumer\n"
             <<"Observed transport_bytes="<<total_bytes<<" complete_frames="<<complete
             <<" owning_models="<<owned<<" email_values=2 normal_writer_rejections=2\n";
}
