// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_stream.hpp>
#include <cassert>
#include <iostream>
#include <sstream>
namespace wire=cx::model::capnp::impl;
namespace stream=cx::model::capnp::stream_impl;
int main() {
    wire::Builder builder;
    auto root=builder.root().init_struct({1,0});
    assert(root && root->set_scalar<std::uint64_t>(0,42));
    auto frame=builder.finish();
    assert(frame);
    std::size_t bytes=0,terminal=0,repeated=0,recovered=0,owned=0;
    for(bool packed:{false,true}) {
        std::ostringstream output(std::ios::binary);
        assert(stream::write_message(output,frame->bytes(),packed));
        const auto payload=output.str();
        bytes+=payload.size();
        std::istringstream input(payload,std::ios::binary);
        stream::StreamReader reader(input,packed);
        auto first=reader.next();
        assert(first && *first);
        auto eof=reader.next();
        assert(eof && !*eof && reader.buffered_bytes()==0);
        ++terminal;
        input.clear(); input.seekg(0);
        auto repeat=reader.next();
        assert(repeat && !*repeat && input.tellg()==std::streampos(0)); ++repeated;
        auto decoded=wire::Reader::parse(**first);
        assert(decoded && *decoded->root().as_struct()->scalar<std::uint64_t>(0)==42); ++owned;
        // An ordinary stream failure is terminal for that reader, even if
        // caller later clears the std::istream and constructs a new reader.
        std::istringstream broken(payload,std::ios::binary);
        broken.setstate(std::ios::badbit);
        stream::StreamReader failed(broken,packed);
        auto error=failed.next();
        assert(!error && error.error().kind==wire::ErrorCode::io_error && failed.buffered_bytes()==0);
        ++terminal;
        broken.clear(); broken.seekg(0);
        auto again=failed.next();
        assert(!again && again.error().kind==error.error().kind && broken.tellg()==std::streampos(0)); ++repeated;
        stream::StreamReader fresh(broken,packed);
        auto good=fresh.next();
        assert(good && *good);
        auto native=wire::Reader::parse(**good);
        assert(native && *native->root().as_struct()->scalar<std::uint64_t>(0)==42); ++recovered;
    }
    assert(terminal==4 && repeated==4 && recovered==2 && owned==2);
    std::cout<<"PASS Capnp standard stream reader stable terminal ownership\n"
             <<"Observed transport_bytes="<<bytes<<" terminal_outcomes="<<terminal<<" repeats_without_read="<<repeated
             <<" fresh_reader_recovered="<<recovered<<" retained_owned_frames="<<owned<<" buffered_after_terminal=0\n";
}
