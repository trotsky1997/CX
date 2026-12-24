// SPDX-License-Identifier: Apache-2.0
#include "unit.hpp"
#include <array>
#include <string_view>
namespace cp=cx::model::capnp;
int main() {
    // Independently specified standard little-endian single-segment frame.
    auto scalar=unit::frame({{std::uint64_t(1)<<32,42}});
    auto reader=cp::Reader::parse(scalar); CHECK(reader);
    auto root=reader->root().as_struct(); CHECK(root);
    CHECK(*root->scalar<std::uint64_t>(0)==42);
    CHECK(*root->scalar<std::uint64_t>(64,123)==123); // Older struct, newer field.
    CHECK(root->pointer(12).is_null());
    CHECK(*root->pointer(12).text("fallback")=="fallback");
    CHECK(!root->scalar<std::uint32_t>(1));
    CHECK(root->position().byte==16);
    // XOR defaults preserve an exact unsigned integer, above JSON's 2^53 boundary.
    auto defaults=unit::frame({{std::uint64_t(1)<<32,0}});
    auto dr=cp::Reader::parse(defaults); CHECK(dr);
    auto ds=dr->root().as_struct(); CHECK(ds);
    CHECK(*ds->scalar<std::uint64_t>(0,0xfedcba9876543210ull)==0xfedcba9876543210ull);
    // A single far pointer lands on a relative struct pointer in segment one.
    auto single=unit::frame({{(std::uint64_t(1)<<32)|2},{std::uint64_t(1)<<32,99}});
    auto sr=cp::Reader::parse(single); CHECK(sr);
    auto ss=sr->root().as_struct(); CHECK(ss); CHECK(*ss->scalar<std::uint64_t>(0)==99);
    // A double-far landing pad: segment 1 points directly at data in segment 2.
    auto twice=unit::frame({{(std::uint64_t(1)<<32)|6},{(std::uint64_t(2)<<32)|2,std::uint64_t(1)<<32},{77}});
    auto tr=cp::Reader::parse(twice); CHECK(tr);
    auto ts=tr->root().as_struct(); CHECK(ts); CHECK(*ts->scalar<std::uint64_t>(0)==77);
    // Negative relative offset can refer to an earlier word, independently of host alignment.
    auto back=unit::frame({{(std::uint64_t(1)<<48), (std::uint64_t(1)<<32)|0xfffffff8ull}});
    auto br=cp::Reader::parse(back); CHECK(br);
    auto bs=br->root().as_struct(); CHECK(bs);
    auto earlier=bs->pointer(0).as_struct(); CHECK(earlier);
    CHECK(*earlier->scalar<std::uint64_t>(0)==(std::uint64_t(1)<<48));
    // Bool list: ten elements, packed least-significant-bit first.
    auto bits=unit::frame({{1|(std::uint64_t(1)<<32)|(std::uint64_t(10)<<35),0x201}});
    auto lr=cp::Reader::parse(bits); CHECK(lr); auto list=lr->root().as_list(); CHECK(list);
    CHECK(list->size()==10); CHECK(*list->scalar<bool>(0)); CHECK(!*list->scalar<bool>(1)); CHECK(*list->scalar<bool>(9));
    CHECK(!list->scalar<bool>(10)); CHECK(!list->structure(0));
    // A primitive list can be read through its compatible struct prefix.
    auto small=unit::frame({{1|(std::uint64_t(3)<<32)|(std::uint64_t(2)<<35),0x1234002a}});
    auto pr=cp::Reader::parse(small); CHECK(pr); auto pl=pr->root().as_list(); CHECK(pl);
    auto pe=pl->structure(1); CHECK(pe); CHECK(*pe->scalar<std::uint16_t>(0)==0x1234);
    CHECK(*pe->scalar<std::uint32_t>(0,88)==88);
    // Inline composite list: two records, each one data word.
    auto composite=unit::frame({{1|(std::uint64_t(7)<<32)|(std::uint64_t(2)<<35),(std::uint64_t(1)<<32)|8,7,8}});
    auto cr=cp::Reader::parse(composite); CHECK(cr); auto cl=cr->root().as_list(); CHECK(cl); CHECK(cl->size()==2);
    auto c1=cl->structure(1); CHECK(c1); CHECK(*c1->scalar<std::uint64_t>(0)==8);
    CHECK(!cl->structure(2)); CHECK(*cl->scalar<std::uint64_t>(0)==7);
    // Byte lists distinguish Data and NUL-terminated UTF-8 Text.
    auto text=unit::frame({{1|(std::uint64_t(2)<<32)|(std::uint64_t(4)<<35),0x0000000000a9c341}});
    auto ur=cp::Reader::parse(text); CHECK(ur); auto tv=ur->root().text(); CHECK(tv); CHECK(*tv==std::string_view("A\xc3\xa9",3));
    auto raw=ur->root().data(); CHECK(raw); CHECK(raw->size()==4);
    auto nozero=unit::frame({{1|(std::uint64_t(2)<<32)|(std::uint64_t(1)<<35),65}});
    auto nr=cp::Reader::parse(nozero); CHECK(nr); CHECK(!nr->root().text());
    auto badutf=unit::frame({{1|(std::uint64_t(2)<<32)|(std::uint64_t(3)<<35),0x000080c0}});
    auto ir=cp::Reader::parse(badutf); CHECK(ir); auto invalid=ir->root().text(); CHECK(!invalid); CHECK(invalid.error().kind==cp::ErrorCode::invalid_text);
    // Framing and addressed object bounds produce positions, without reading out of range.
    for (std::size_t n=0;n<scalar.size();++n) { auto partial=cp::Reader::parse(scalar.bytes().first(n)); CHECK(!partial); }
    auto outside=unit::frame({{(std::uint64_t(1)<<32)|0x7ffffffc}});
    auto orr=cp::Reader::parse(outside); CHECK(orr); auto object=orr->root().as_struct(); CHECK(!object); CHECK(object.error().kind==cp::ErrorCode::out_of_bounds);
    auto cap=unit::frame({{3}}); auto car=cp::Reader::parse(cap); CHECK(car); auto capability=car->root().as_struct(); CHECK(!capability); CHECK(capability.error().kind==cp::ErrorCode::unsupported_capability);
    cp::Limits limited; limited.max_segments=1; CHECK(!cp::Reader::parse(single,limited));
    limited={}; limited.traversal_words=0; auto budget=cp::Reader::parse(scalar,limited); CHECK(budget); CHECK(!budget->root().as_struct());
    limited={}; limited.max_depth=0; auto depth=cp::Reader::parse(scalar,limited); CHECK(depth); CHECK(!depth->root().as_struct());
    auto emptylist=unit::frame({{1|(std::uint64_t(100)<<35)}});
    limited={}; limited.max_list_elements=99; auto er=cp::Reader::parse(emptylist,limited); CHECK(er); CHECK(!er->root().as_list());
    limited={}; limited.traversal_words=99; auto zr=cp::Reader::parse(emptylist,limited); CHECK(zr); CHECK(!zr->root().as_list());
}
