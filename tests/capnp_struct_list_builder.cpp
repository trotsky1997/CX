// SPDX-License-Identifier: Apache-2.0
#include "../support/cx/model/capnp_struct_list_builder.hpp"
#include <cassert>
#include <cstdint>
#include <utility>

using namespace cx::model::capnp;

int main() {
    // Two data words and two pointers. Scalar defaults are XOR encoded.
    const impl::StructLayout layout{2, 2};
    impl::Builder source;
    auto root = source.root().init_struct(layout);
    assert(root);
    assert(root->set_scalar<std::uint32_t>(0, 42, 7));
    assert(root->set_scalar<double>(64, 3.5, 1.25));
    auto name = root->pointer(0);
    assert(name && name->set_text("Alice"));
    auto children = root->pointer(1);
    assert(children);
    auto nested = children->init_struct_list({1, 1}, 2);
    assert(nested);
    for (std::size_t i = 0; i < 2; ++i) {
        auto child = nested->structure(i);
        assert(child);
        assert(child->set_scalar<std::int32_t>(0, -10 - static_cast<std::int32_t>(i)));
        auto label = child->pointer(0);
        assert(label && label->set_text(i == 0 ? "first" : "second"));
    }
    auto first = source.finish();
    assert(first);

    impl::Builder other;
    auto second_root = other.root().init_struct(layout);
    assert(second_root);
    assert(second_root->set_scalar<std::uint32_t>(0, 7, 7));
    assert(second_root->set_scalar<double>(64, 1.25, 1.25));
    auto second = other.finish();
    assert(second);

    dynamic::Options options;
    options.preferred_segment_words = 4;
    dynamic::StructListBuilder list(layout, options);
    assert(list.append_message(first->bytes()));
    assert(list.append_message(second->bytes()));
    assert(list.size() == 2);
    auto output = list.finish();
    assert(output);
    auto reader = impl::Reader::parse(*output);
    assert(reader);
    auto entries = reader->root().as_list();
    assert(entries && entries->size() == 2);
    assert(entries->element_size() == impl::ElementSize::composite);
    assert(entries->structure_layout() == layout);
    auto a = entries->structure(0);
    auto b = entries->structure(1);
    assert(a && b);
    assert(a->scalar<std::uint32_t>(0, 7).value() == 42);
    assert(a->scalar<double>(64, 1.25).value() == 3.5);
    assert(a->pointer(0).text().value() == "Alice");
    auto child_list = a->pointer(1).as_list();
    assert(child_list && child_list->size() == 2);
    auto child = child_list->structure(1);
    assert(child);
    assert(child->scalar<std::int32_t>(0).value() == -11);
    assert(child->pointer(0).text().value() == "second");
    assert(b->scalar<std::uint32_t>(0, 7).value() == 7);
    assert(b->scalar<double>(64, 1.25).value() == 1.25);
    assert(b->pointer(0).is_null());

    impl::Builder wrong;
    assert(wrong.root().init_struct({1, 0}));
    auto wrong_message = wrong.finish();
    assert(wrong_message);
    assert(!list.append_message(wrong_message->bytes()));
    assert(list.size() == 2);
    list.clear();
    auto empty = list.finish();
    assert(empty);
    auto empty_reader = impl::Reader::parse(*empty);
    assert(empty_reader);
    auto empty_list = empty_reader->root().as_list();
    assert(empty_list && empty_list->size() == 0);
    assert(empty_list->element_size() == impl::ElementSize::composite);
}
