// SPDX-License-Identifier: Apache-2.0
#include "unit.hpp"
#include <cx/model/capnp_stream.hpp>
#include <sstream>
#include <streambuf>
#include <algorithm>
#include <array>
#include <iostream>
namespace cp=cx::model::capnp;
int main() {
    std::size_t feed_bytes=0,decoded_frames=0,waiting_reads=0,stream_frames=0,stream_bytes=0,clean_eof=0,short_requested=0,short_accepted=0,limit_errors=0,truncations=0;
    auto first=unit::frame({{std::uint64_t(1)<<32,0x0123456789abcdefull}});
    auto second=unit::frame({{std::uint64_t(1)<<32,88}});
    std::vector<std::byte> joined(first.bytes().begin(),first.bytes().end());
    joined.insert(joined.end(),second.bytes().begin(),second.bytes().end());
    CHECK(!cp::Reader::parse(joined));
    auto one=cp::Reader::parse_one(joined); CHECK(one); CHECK(one->consumed_bytes()==first.size());
    auto two=cp::Reader::parse_one(cx::Bytes(joined).subspan(one->consumed_bytes())); CHECK(two); CHECK(two->consumed_bytes()==second.size());
    for (bool packed:{false,true}) {
        cx::Buffer transport;
        if (packed) { auto compressed=cp::pack(joined); CHECK(compressed); transport=std::move(*compressed); }
        else transport=cx::Buffer::copy(joined);
        cp::FrameDecoder decoder(packed);
        std::size_t received=0;
        for (auto byte:transport.bytes()) {
            const std::array chunk{byte}; CHECK(decoder.feed(chunk));
            ++feed_bytes; auto next=decoder.next(); CHECK(next);
            if(!*next) ++waiting_reads;
            if (*next) {
                ++received; ++decoded_frames; auto message=cp::Reader::parse(**next); CHECK(message);
                auto root=message->root().as_struct(); CHECK(root);
                CHECK(*root->scalar<std::uint64_t>(0)==(received==1?0x0123456789abcdefull:88));
            }
        }
        CHECK(decoder.finish_input()); CHECK(received==2); auto end=decoder.next(); CHECK(end); CHECK(!*end); ++clean_eof;
        CHECK(!decoder.feed(std::array{std::byte{0}}));
    }
    // Standard packed runs, specified independently from this encoder.
    const std::array<std::byte,2> zeros{std::byte{0},std::byte{2}};
    auto zero_run=cp::unpack(zeros); CHECK(zero_run); CHECK(zero_run->size()==24);
    CHECK(std::all_of(zero_run->bytes().begin(),zero_run->bytes().end(),[](auto b){return b==std::byte{};}));
    const std::array<std::byte,18> raw{std::byte{255},std::byte{1},std::byte{2},std::byte{3},std::byte{4},std::byte{5},std::byte{6},std::byte{7},std::byte{8},std::byte{1},std::byte{9},std::byte{0},std::byte{0},std::byte{0},std::byte{0},std::byte{0},std::byte{0},std::byte{10}};
    auto raw_run=cp::unpack(raw); CHECK(raw_run); CHECK(raw_run->size()==16);
    CHECK(raw_run->bytes()[0]==std::byte{1}); CHECK(raw_run->bytes()[8]==std::byte{9}); CHECK(raw_run->bytes()[15]==std::byte{10});
    CHECK(!cp::unpack(cx::Bytes(raw).first(raw.size()-1)));
    CHECK(!cp::unpack(std::array{std::byte{0}}));
    CHECK(!cp::pack(std::array{std::byte{1}}));
    cp::Limits limited; limited.max_message_bytes=16; CHECK(!cp::unpack(zeros,limited));
    // Partial transport at EOF is distinct from a complete empty stream.
    cp::FrameDecoder partial;
    CHECK(partial.feed(first.bytes().first(first.size()-1))); CHECK(partial.finish_input());
    auto truncated=partial.next(); CHECK(!truncated); CHECK(truncated.error().kind==cp::ErrorCode::truncated); ++truncations;
    cp::FrameDecoder badpacked(true); CHECK(badpacked.feed(std::array{std::byte{255}})); CHECK(!badpacked.finish_input());
    cp::FrameDecoder empty; CHECK(empty.finish_input()); auto nothing=empty.next(); CHECK(nothing); CHECK(!*nothing);
    // Queue limits apply before a caller can accumulate an unbounded transport backlog.
    limited={}; limited.max_message_bytes=8; cp::FrameDecoder bounded(false,limited); auto limit=bounded.feed(first.bytes()); CHECK(!limit); CHECK(limit.error().kind==cp::ErrorCode::limit); ++limit_errors;
    // Standard padding in the segment table: two segments need four 32-bit table entries.
    auto multi=unit::frame({{(std::uint64_t(1)<<32)|2},{std::uint64_t(1)<<32,5}});
    auto mp=cp::pack(multi.bytes()); CHECK(mp); auto mu=cp::unpack(mp->bytes()); CHECK(mu);
    CHECK(std::equal(mu->bytes().begin(),mu->bytes().end(),multi.bytes().begin(),multi.bytes().end()));

    // Ordinary standard streams preserve message boundaries and caller ownership.
    for (bool packed:{false,true}) {
        std::ostringstream destination(std::ios::binary);
        CHECK(cp::write_message(destination,first.bytes(),packed));
        CHECK(cp::write_message(destination,second.bytes(),packed));
        stream_bytes+=destination.str().size();
        std::istringstream source(destination.str(),std::ios::binary);
        source.exceptions(std::ios::badbit|std::ios::failbit);
        cp::StreamReader messages(source,packed);
        auto a=messages.next(); CHECK(a); CHECK(*a);
        auto b=messages.next(); CHECK(b); CHECK(*b);
        auto done=messages.next(); CHECK(done); CHECK(!*done);
        CHECK((**a).size()==first.size()); CHECK((**b).size()==second.size());
        auto ar=cp::Reader::parse(**a),br=cp::Reader::parse(**b); CHECK(ar&&br);
        auto ao=ar->root().as_struct(),bo=br->root().as_struct(); CHECK(ao&&bo);
        CHECK(*ao->scalar<std::uint64_t>(0)==0x0123456789abcdefull);
        CHECK(*bo->scalar<std::uint64_t>(0)==88);
        stream_frames+=2; ++clean_eof;
    }
    struct ShortOutput final : std::streambuf {
        std::size_t requested=0,accepted=0;
        std::streamsize xsputn(const char*,std::streamsize count) override {
            requested+=static_cast<std::size_t>(count);
            auto short_count=count?count-1:0;
            accepted+=static_cast<std::size_t>(short_count);
            return short_count;
        }
    } short_output;
    std::ostream short_stream(&short_output);
    auto short_write=cp::write_message(short_stream,first.bytes()); CHECK(!short_write);
    CHECK(short_write.error().kind==cp::ErrorCode::io_error);
    short_requested=short_output.requested; short_accepted=short_output.accepted;
    CHECK(short_requested==first.size() && short_accepted+1==short_requested);
    std::istringstream broken("x"); broken.setstate(std::ios::badbit);
    cp::StreamReader broken_input(broken); auto io=broken_input.next(); CHECK(!io); CHECK(io.error().kind==cp::ErrorCode::io_error);
    CHECK(decoded_frames==4&&waiting_reads>0&&stream_frames==4&&clean_eof==4&&limit_errors==1&&truncations==1);
    CHECK(feed_bytes==decoded_frames+waiting_reads);
    std::cout<<"PASS standard native incremental stream workflow\n"
             <<"Observed feed_bytes="<<feed_bytes<<" waiting_reads="<<waiting_reads<<" decoded_frames="<<decoded_frames
             <<" stream_bytes="<<stream_bytes<<" stream_frames="<<stream_frames<<" clean_eof="<<clean_eof
             <<" short_requested="<<short_requested<<" short_accepted="<<short_accepted
             <<" limit_errors="<<limit_errors<<" truncations="<<truncations<<"\n";
}
