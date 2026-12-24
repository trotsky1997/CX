// SPDX-License-Identifier: Apache-2.0
#include <cx/http/http2_frame.hpp>

#include <array>
#include <cassert>

using namespace cx;
using namespace cx::http;

int main() {
    Http2Frame ping{6, 0, 0, {std::byte{0},std::byte{1},std::byte{2},std::byte{3},std::byte{4},std::byte{5},std::byte{6},std::byte{7}}};
    const std::array<std::byte,17> wire{std::byte{0},std::byte{0},std::byte{8},std::byte{6},std::byte{0},std::byte{0},std::byte{0},std::byte{0},std::byte{0},std::byte{0},std::byte{1},std::byte{2},std::byte{3},std::byte{4},std::byte{5},std::byte{6},std::byte{7}};
    auto encoded=encode_http2_frame(ping); assert(encoded && std::equal(encoded->begin(),encoded->end(),wire.begin(),wire.end()));
    auto decoded=decode_http2_frame(wire); assert(decoded && decoded->type==6 && decoded->payload==ping.payload);
    Http2Frame data{0,0,1,{std::byte{'h'},std::byte{'i'}}}; auto data_wire=encode_http2_frame(data); assert(data_wire);
    Http2FrameDecoder decoder; auto first=decoder.feed(Bytes(*data_wire).first(4)); assert(first && first->consumed==4 && !decoder.has_frame());
    auto second=decoder.feed(Bytes(*data_wire).subspan(4)); assert(second && decoder.has_frame()); auto got=decoder.take_frame(); assert(got && got->payload==data.payload);
    Http2Frame unknown{0xf0,0x5a,0,{std::byte{9}}}; auto unknown_wire=encode_http2_frame(unknown); assert(unknown_wire); auto retained=decode_http2_frame(*unknown_wire); assert(retained && retained->type==0xf0 && retained->payload==unknown.payload);
    Http2Frame settings{4,0,0,{std::byte{0},std::byte{2},std::byte{0},std::byte{0},std::byte{0},std::byte{0}}}; assert(encode_http2_frame(settings));
    Http2ClientPrefaceDecoder preface; auto p1=preface.feed(Bytes(reinterpret_cast<const std::byte*>(http2_client_preface),7)); assert(p1 && !*p1); auto p2=preface.feed(Bytes(reinterpret_cast<const std::byte*>(http2_client_preface+7),sizeof(http2_client_preface)-1-7)); assert(p2 && *p2);
}
