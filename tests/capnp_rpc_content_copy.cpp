// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp.hpp>
#include <cx/model/capnp_rpc_content_copy.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <string>
#include <string_view>

namespace {
namespace wire = ::cx::model::capnp::impl;
namespace rpc = ::cx::model::capnp::rpc::standard;

int g_failures = 0;

void expect_true(bool condition, const char* expr, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expr << '\n';
        ++g_failures;
    }
}

#define CHECK(expr) expect_true(static_cast<bool>(expr), #expr, __LINE__)

void test_null_root() {
    wire::Builder src;
    CHECK(src.root().clear().has_value());
    auto src_buf = src.finish();
    CHECK(src_buf.has_value());
    auto reader = wire::Reader::parse(*src_buf);
    CHECK(reader.has_value());

    wire::Builder dst;
    wire::Limits zero_words{};
    zero_words.traversal_words = 0;
    auto copied = rpc::copy_rpc_content(reader->root(), dst.root(), 0, zero_words);
    CHECK(copied.has_value());

    auto dst_buf = dst.finish();
    CHECK(dst_buf.has_value());
    auto out_reader = wire::Reader::parse(*dst_buf);
    CHECK(out_reader.has_value());
    CHECK(out_reader->root().is_null());
}

void test_root_capability_and_bounds() {
    wire::Builder src;
    CHECK(src.root().set_capability_index(2).has_value());
    auto src_buf = src.finish();
    CHECK(src_buf.has_value());
    auto reader = wire::Reader::parse(*src_buf);
    CHECK(reader.has_value());

    wire::Builder ok_dst;
    auto ok = rpc::copy_rpc_content(reader->root(), ok_dst.root(), 3);
    CHECK(ok.has_value());
    auto ok_buf = ok_dst.finish();
    CHECK(ok_buf.has_value());
    auto ok_reader = wire::Reader::parse(*ok_buf);
    CHECK(ok_reader.has_value());
    auto cap = ok_reader->root().capability_index();
    CHECK(cap.has_value());
    if (cap) CHECK(*cap == 2U);

    wire::Builder fail_equal;
    auto too_small = rpc::copy_rpc_content(reader->root(), fail_equal.root(), 2);
    CHECK(!too_small.has_value());
    if (!too_small) CHECK(too_small.error().kind == wire::ErrorCode::out_of_bounds);

    wire::Builder fail_zero;
    auto zero_caps = rpc::copy_rpc_content(reader->root(), fail_zero.root(), 0);
    CHECK(!zero_caps.has_value());
    if (!zero_caps) CHECK(zero_caps.error().kind == wire::ErrorCode::out_of_bounds);
}

void test_nested_struct_list_and_capabilities() {
    const std::array<std::byte, 4> raw_bytes{
        std::byte{0x00}, std::byte{0x7f}, std::byte{0x80}, std::byte{0xff}
    };

    wire::Builder src;
    auto root_struct = src.root().init_struct(wire::StructLayout{3, 5});
    CHECK(root_struct.has_value());
    CHECK(root_struct->set_scalar<std::uint64_t>(0, 0x0123456789abcdefULL).has_value());
    CHECK(root_struct->set_scalar<std::int32_t>(64, -123456).has_value());
    CHECK(root_struct->set_scalar<bool>(96, true).has_value());
    CHECK(root_struct->set_scalar<double>(128, 3.25).has_value());

    {
        auto p0 = root_struct->pointer(0);
        CHECK(p0.has_value());
        CHECK(p0->set_text("hello capnp rpc").has_value());

        auto p1 = root_struct->pointer(1);
        CHECK(p1.has_value());
        CHECK(p1->set_data(wire::Bytes{raw_bytes.data(), raw_bytes.size()}).has_value());

        auto p2 = root_struct->pointer(2);
        CHECK(p2.has_value());
        auto nested = p2->init_struct(wire::StructLayout{1, 2});
        CHECK(nested.has_value());
        CHECK(nested->set_scalar<std::uint64_t>(0, 0xfeedfacecafebeefULL).has_value());
        auto np0 = nested->pointer(0);
        CHECK(np0.has_value());
        CHECK(np0->set_capability_index(0).has_value());
        auto np1 = nested->pointer(1);
        CHECK(np1.has_value());
        CHECK(np1->clear().has_value());

        auto p3 = root_struct->pointer(3);
        CHECK(p3.has_value());
        auto ptr_list = p3->init_list(wire::ElementSize::pointer, 3);
        CHECK(ptr_list.has_value());
        auto pl0 = ptr_list->pointer(0);
        CHECK(pl0.has_value());
        CHECK(pl0->set_capability_index(1).has_value());
        auto pl1 = ptr_list->pointer(1);
        CHECK(pl1.has_value());
        CHECK(pl1->clear().has_value());
        auto pl2 = ptr_list->pointer(2);
        CHECK(pl2.has_value());
        auto bits = pl2->init_list(wire::ElementSize::bit, 7);
        CHECK(bits.has_value());
        const std::array<bool, 7> expected_bits{true, false, true, true, false, false, true};
        for (std::size_t i = 0; i < expected_bits.size(); ++i) {
            CHECK(bits->set_scalar<bool>(i, expected_bits[i]).has_value());
        }

        auto p4 = root_struct->pointer(4);
        CHECK(p4.has_value());
        auto comp = p4->init_struct_list(wire::StructLayout{1, 1}, 2);
        CHECK(comp.has_value());
        auto c0 = comp->structure(0);
        CHECK(c0.has_value());
        CHECK(c0->set_scalar<std::uint64_t>(0, 1001ULL).has_value());
        auto c0p = c0->pointer(0);
        CHECK(c0p.has_value());
        CHECK(c0p->set_capability_index(2).has_value());

        auto c1 = comp->structure(1);
        CHECK(c1.has_value());
        CHECK(c1->set_scalar<std::uint64_t>(0, 2002ULL).has_value());
        auto c1p = c1->pointer(0);
        CHECK(c1p.has_value());
        auto u32s = c1p->init_list(wire::ElementSize::four_bytes, 3);
        CHECK(u32s.has_value());
        CHECK(u32s->set_scalar<std::uint32_t>(0, 10U).has_value());
        CHECK(u32s->set_scalar<std::uint32_t>(1, 20U).has_value());
        CHECK(u32s->set_scalar<std::uint32_t>(2, 30U).has_value());
    }

    auto src_buf = src.finish();
    CHECK(src_buf.has_value());
    auto src_reader = wire::Reader::parse(*src_buf);
    CHECK(src_reader.has_value());

    wire::Builder dst;
    auto copied = rpc::copy_rpc_content(src_reader->root(), dst.root(), 3);
    CHECK(copied.has_value());

    auto dst_buf = dst.finish();
    CHECK(dst_buf.has_value());
    auto out_reader = wire::Reader::parse(*dst_buf);
    CHECK(out_reader.has_value());

    auto out_root = out_reader->root().as_struct();
    CHECK(out_root.has_value());
    CHECK(out_root->layout() == (wire::StructLayout{3, 5}));
    auto w0 = out_root->scalar<std::uint64_t>(0);
    CHECK(w0.has_value() && *w0 == 0x0123456789abcdefULL);
    auto i32 = out_root->scalar<std::int32_t>(64);
    CHECK(i32.has_value() && *i32 == -123456);
    auto flag = out_root->scalar<bool>(96);
    CHECK(flag.has_value() && *flag);
    auto dbl = out_root->scalar<double>(128);
    CHECK(dbl.has_value() && *dbl == 3.25);

    auto txt = out_root->pointer(0).text();
    CHECK(txt.has_value() && *txt == "hello capnp rpc");

    auto dat = out_root->pointer(1).data();
    CHECK(dat.has_value() && dat->size() == raw_bytes.size());
    if (dat && dat->size() == raw_bytes.size()) {
        for (std::size_t i = 0; i < raw_bytes.size(); ++i) {
            CHECK((*dat)[i] == raw_bytes[i]);
        }
    }

    auto out_nested = out_root->pointer(2).as_struct();
    CHECK(out_nested.has_value());
    CHECK(out_nested->layout() == (wire::StructLayout{1, 2}));
    auto nw0 = out_nested->scalar<std::uint64_t>(0);
    CHECK(nw0.has_value() && *nw0 == 0xfeedfacecafebeefULL);
    auto ncap = out_nested->pointer(0).capability_index();
    CHECK(ncap.has_value() && *ncap == 0U);
    CHECK(out_nested->pointer(1).is_null());

    auto out_plist = out_root->pointer(3).as_list();
    CHECK(out_plist.has_value());
    CHECK(out_plist->element_size() == wire::ElementSize::pointer);
    CHECK(out_plist->size() == 3U);
    auto pe0 = out_plist->pointer(0);
    CHECK(pe0.has_value());
    auto pe0_cap = pe0->capability_index();
    CHECK(pe0_cap.has_value() && *pe0_cap == 1U);
    auto pe1 = out_plist->pointer(1);
    CHECK(pe1.has_value() && pe1->is_null());
    auto pe2 = out_plist->pointer(2);
    CHECK(pe2.has_value());
    auto out_bits = pe2->as_list();
    CHECK(out_bits.has_value());
    CHECK(out_bits->element_size() == wire::ElementSize::bit);
    CHECK(out_bits->size() == 7U);
    const std::array<bool, 7> expected_bits{true, false, true, true, false, false, true};
    for (std::size_t i = 0; i < expected_bits.size(); ++i) {
        auto bit = out_bits->scalar<bool>(i);
        CHECK(bit.has_value() && *bit == expected_bits[i]);
    }

    auto out_comp = out_root->pointer(4).as_list();
    CHECK(out_comp.has_value());
    CHECK(out_comp->element_size() == wire::ElementSize::composite);
    CHECK(out_comp->size() == 2U);
    auto oc0 = out_comp->structure(0);
    CHECK(oc0.has_value());
    auto oc0_val = oc0->scalar<std::uint64_t>(0);
    CHECK(oc0_val.has_value() && *oc0_val == 1001ULL);
    auto oc0_cap = oc0->pointer(0).capability_index();
    CHECK(oc0_cap.has_value() && *oc0_cap == 2U);

    auto oc1 = out_comp->structure(1);
    CHECK(oc1.has_value());
    auto oc1_val = oc1->scalar<std::uint64_t>(0);
    CHECK(oc1_val.has_value() && *oc1_val == 2002ULL);
    auto oc1_list = oc1->pointer(0).as_list();
    CHECK(oc1_list.has_value());
    CHECK(oc1_list->element_size() == wire::ElementSize::four_bytes);
    CHECK(oc1_list->size() == 3U);
    auto u0 = oc1_list->scalar<std::uint32_t>(0);
    auto u1 = oc1_list->scalar<std::uint32_t>(1);
    auto u2 = oc1_list->scalar<std::uint32_t>(2);
    CHECK(u0.has_value() && *u0 == 10U);
    CHECK(u1.has_value() && *u1 == 20U);
    CHECK(u2.has_value() && *u2 == 30U);

    // capability_count = 2 must reject index 2 nested inside the composite list.
    wire::Builder cap_limit_dst;
    auto cap_limit = rpc::copy_rpc_content(src_reader->root(), cap_limit_dst.root(), 2);
    CHECK(!cap_limit.has_value());
    if (!cap_limit) CHECK(cap_limit.error().kind == wire::ErrorCode::out_of_bounds);
}

void test_scalar_element_layouts() {
    wire::Builder src;
    auto root = src.root().init_struct(wire::StructLayout{0, 6});
    CHECK(root.has_value());

    CHECK(root->pointer(0).value().init_list(wire::ElementSize::empty, 5).has_value());

    auto b8 = root->pointer(1)->init_list(wire::ElementSize::byte, 4);
    CHECK(b8.has_value());
    for (std::uint8_t i = 0; i < 4; ++i) CHECK(b8->set_scalar<std::uint8_t>(i, static_cast<std::uint8_t>(i + 10)).has_value());

    auto b16 = root->pointer(2)->init_list(wire::ElementSize::two_bytes, 3);
    CHECK(b16.has_value());
    for (std::uint16_t i = 0; i < 3; ++i) CHECK(b16->set_scalar<std::uint16_t>(i, static_cast<std::uint16_t>(0x1000U + i)).has_value());

    auto b32 = root->pointer(3)->init_list(wire::ElementSize::four_bytes, 2);
    CHECK(b32.has_value());
    CHECK(b32->set_scalar<std::uint32_t>(0, 0xdeadbeefU).has_value());
    CHECK(b32->set_scalar<std::uint32_t>(1, 0x12345678U).has_value());

    auto b64 = root->pointer(4)->init_list(wire::ElementSize::eight_bytes, 2);
    CHECK(b64.has_value());
    CHECK(b64->set_scalar<std::uint64_t>(0, 0x1122334455667788ULL).has_value());
    CHECK(b64->set_scalar<std::uint64_t>(1, 0x99aabbccddeeff00ULL).has_value());

    CHECK(root->pointer(5)->init_struct_list(wire::StructLayout{2, 1}, 0).has_value());

    auto src_buf = src.finish();
    CHECK(src_buf.has_value());
    auto reader = wire::Reader::parse(*src_buf);
    CHECK(reader.has_value());

    wire::Builder dst;
    CHECK(rpc::copy_rpc_content(reader->root(), dst.root(), 0).has_value());
    auto dst_buf = dst.finish();
    CHECK(dst_buf.has_value());
    auto out_reader = wire::Reader::parse(*dst_buf);
    CHECK(out_reader.has_value());

    auto out_root = out_reader->root().as_struct();
    CHECK(out_root.has_value());

    auto l0 = out_root->pointer(0).as_list();
    CHECK(l0.has_value() && l0->element_size() == wire::ElementSize::empty && l0->size() == 5U);

    auto l1 = out_root->pointer(1).as_list();
    CHECK(l1.has_value() && l1->element_size() == wire::ElementSize::byte && l1->size() == 4U);
    for (std::uint8_t i = 0; i < 4; ++i) {
        auto v = l1->scalar<std::uint8_t>(i);
        CHECK(v.has_value() && *v == static_cast<std::uint8_t>(i + 10));
    }

    auto l2 = out_root->pointer(2).as_list();
    CHECK(l2.has_value() && l2->element_size() == wire::ElementSize::two_bytes && l2->size() == 3U);
    for (std::uint16_t i = 0; i < 3; ++i) {
        auto v = l2->scalar<std::uint16_t>(i);
        CHECK(v.has_value() && *v == static_cast<std::uint16_t>(0x1000U + i));
    }

    auto l3 = out_root->pointer(3).as_list();
    CHECK(l3.has_value() && l3->element_size() == wire::ElementSize::four_bytes && l3->size() == 2U);
    CHECK(l3->scalar<std::uint32_t>(0).value() == 0xdeadbeefU);
    CHECK(l3->scalar<std::uint32_t>(1).value() == 0x12345678U);

    auto l4 = out_root->pointer(4).as_list();
    CHECK(l4.has_value() && l4->element_size() == wire::ElementSize::eight_bytes && l4->size() == 2U);
    CHECK(l4->scalar<std::uint64_t>(0).value() == 0x1122334455667788ULL);
    CHECK(l4->scalar<std::uint64_t>(1).value() == 0x99aabbccddeeff00ULL);

    auto l5 = out_root->pointer(5).as_list();
    CHECK(l5.has_value() && l5->element_size() == wire::ElementSize::composite && l5->size() == 0U);
    CHECK(l5->structure_layout() == (wire::StructLayout{2, 1}));
}

void test_budget_failures() {
    wire::Builder src;
    auto s0 = src.root().init_struct(wire::StructLayout{1, 1});
    CHECK(s0.has_value());
    auto s1 = s0->pointer(0)->init_struct(wire::StructLayout{1, 1});
    CHECK(s1.has_value());
    auto list = s1->pointer(0)->init_list(wire::ElementSize::eight_bytes, 4);
    CHECK(list.has_value());
    for (std::size_t i = 0; i < 4; ++i) {
        CHECK(list->set_scalar<std::uint64_t>(i, i).has_value());
    }

    auto buf = src.finish();
    CHECK(buf.has_value());
    auto reader = wire::Reader::parse(*buf);
    CHECK(reader.has_value());

    {
        wire::Builder dst;
        wire::Limits depth_limit{};
        depth_limit.max_depth = 1;
        auto res = rpc::copy_rpc_content(reader->root(), dst.root(), 0, depth_limit);
        CHECK(!res.has_value());
        if (!res) CHECK(res.error().kind == wire::ErrorCode::limit);
    }

    {
        wire::Builder dst;
        wire::Limits word_limit{};
        word_limit.traversal_words = 4;
        auto res = rpc::copy_rpc_content(reader->root(), dst.root(), 0, word_limit);
        CHECK(!res.has_value());
        if (!res) CHECK(res.error().kind == wire::ErrorCode::limit);
    }

    {
        wire::Builder dst;
        wire::Limits elem_limit{};
        elem_limit.max_list_elements = 3;
        auto res = rpc::copy_rpc_content(reader->root(), dst.root(), 0, elem_limit);
        CHECK(!res.has_value());
        if (!res) CHECK(res.error().kind == wire::ErrorCode::limit);
    }

    {
        wire::Builder cap_src;
        CHECK(cap_src.root().set_capability_index(0).has_value());
        auto cap_buf = cap_src.finish();
        CHECK(cap_buf.has_value());
        auto cap_reader = wire::Reader::parse(*cap_buf);
        CHECK(cap_reader.has_value());

        wire::Builder dst;
        wire::Limits zero_words{};
        zero_words.traversal_words = 0;
        auto res = rpc::copy_rpc_content(cap_reader->root(), dst.root(), 1, zero_words);
        CHECK(!res.has_value());
        if (!res) CHECK(res.error().kind == wire::ErrorCode::limit);
    }
}

void test_malformed_and_expired_failures() {
    // 1 segment of 2 words: header (8 bytes) + word 0 (root pointer) + word 1 (unused).
    // Root struct pointer with offset = 100 words (out of bounds of segment 0).
    const std::array<std::byte, 24> oob_struct_wire{
        std::byte{0x00}, std::byte{0x00}, std::byte{0x00}, std::byte{0x00},
        std::byte{0x02}, std::byte{0x00}, std::byte{0x00}, std::byte{0x00},
        std::byte{0x90}, std::byte{0x01}, std::byte{0x00}, std::byte{0x00},
        std::byte{0x01}, std::byte{0x00}, std::byte{0x00}, std::byte{0x00},
        std::byte{0x00}, std::byte{0x00}, std::byte{0x00}, std::byte{0x00},
        std::byte{0x00}, std::byte{0x00}, std::byte{0x00}, std::byte{0x00},
    };
    auto oob_reader = wire::Reader::parse(wire::Bytes{oob_struct_wire.data(), oob_struct_wire.size()});
    CHECK(oob_reader.has_value());
    if (oob_reader) {
        wire::Builder dst;
        auto res = rpc::copy_rpc_content(oob_reader->root(), dst.root(), 4);
        CHECK(!res.has_value());
    }

    // Root pointer tag = 3 ("other") with non-zero B field (invalid capability pointer).
    const std::array<std::byte, 24> invalid_other_wire{
        std::byte{0x00}, std::byte{0x00}, std::byte{0x00}, std::byte{0x00},
        std::byte{0x02}, std::byte{0x00}, std::byte{0x00}, std::byte{0x00},
        std::byte{0x07}, std::byte{0x00}, std::byte{0x00}, std::byte{0x00},
        std::byte{0x00}, std::byte{0x00}, std::byte{0x00}, std::byte{0x00},
        std::byte{0x00}, std::byte{0x00}, std::byte{0x00}, std::byte{0x00},
        std::byte{0x00}, std::byte{0x00}, std::byte{0x00}, std::byte{0x00},
    };
    auto other_reader = wire::Reader::parse(wire::Bytes{invalid_other_wire.data(), invalid_other_wire.size()});
    CHECK(other_reader.has_value());
    if (other_reader) {
        wire::Builder dst;
        auto res = rpc::copy_rpc_content(other_reader->root(), dst.root(), 4);
        CHECK(!res.has_value());
    }

    // Expired destination PointerBuilder.
    wire::Builder src;
    CHECK(src.root().set_capability_index(0).has_value());
    auto src_buf = src.finish();
    CHECK(src_buf.has_value());
    auto src_reader = wire::Reader::parse(*src_buf);
    CHECK(src_reader.has_value());

    wire::PointerBuilder expired;
    {
        wire::Builder temp;
        expired = temp.root();
    }
    auto expired_res = rpc::copy_rpc_content(src_reader->root(), expired, 1);
    CHECK(!expired_res.has_value());
    if (!expired_res) CHECK(expired_res.error().kind == wire::ErrorCode::expired_builder);
}
} // namespace

int main() {
    test_null_root();
    test_root_capability_and_bounds();
    test_nested_struct_list_and_capabilities();
    test_scalar_element_layouts();
    test_budget_failures();
    test_malformed_and_expired_failures();
    return g_failures == 0 ? 0 : 1;
}
