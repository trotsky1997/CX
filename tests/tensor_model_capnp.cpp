// SPDX-License-Identifier: Apache-2.0
#include <cx/tensor/model_capnp.hpp>
#include <cassert>
#include <cstdint>
#include <limits>
#include <string_view>
#include <utility>

namespace {
namespace tc = cx::tensor::capnp;

bool has_error(const cx::model::impl::validation_error& error, std::string_view code) {
    for (const auto& issue : error.errors)
        if (issue.type == code) return true;
    return false;
}

tc::ModelMetadata example() {
    tc::ModelMetadata model;
    model.name = "dense";
    model.tensors = {
        {"input", {2, 3}},
        {"weight", {3, 4}},
        {"logits", {2, 4}}
    };
    model.nodes = {{"projection", "matmul", {"input", "weight"}, {"logits"}}};
    model.outputs = {"logits"};
    return model;
}

void owning_round_trip() {
    auto source = example();
    auto encoded = tc::encode_metadata(source);
    assert(encoded);
    source = {};
    auto decoded = tc::decode_metadata(encoded->bytes());
    assert(decoded);
    encoded = {};
    assert(decoded->version == 1);
    assert(decoded->name == "dense");
    assert(decoded->tensors.size() == 3);
    assert(decoded->tensors[1].name == "weight");
    assert((decoded->tensors[1].shape == std::vector<std::uint64_t>{3, 4}));
    assert(decoded->tensors[1].dtype == tc::MetadataDType::f32);
    assert(decoded->tensors[1].device == tc::MetadataDevice::cpu);
    assert(decoded->tensors[1].encoding == tc::MetadataEncoding::dense_row_major);
    assert(decoded->nodes[0].operation == "matmul");
    assert(decoded->nodes[0].inputs[1] == "weight");
    assert(decoded->outputs[0] == "logits");
}

void shape_errors() {
    auto model = example();
    model.tensors[0].shape = {2, 0};
    auto zero = tc::encode_metadata(model);
    assert(!zero && has_error(zero.error(), "shape_dimension"));
    model.tensors[0].shape = {std::numeric_limits<std::uint64_t>::max(), 2};
    auto overflow = tc::encode_metadata(model);
    assert(!overflow && has_error(overflow.error(), "shape_bytes"));
    model.tensors[0].shape = {1, 1, 1};
    tc::MetadataLimits limits;
    limits.max_rank = 2;
    auto rank = tc::encode_metadata(model, limits);
    assert(!rank && has_error(rank.error(), "shape_rank"));
    model.tensors[0].shape.clear();
    assert(tc::encode_metadata(model, limits));
}

void format_errors() {
    auto model = example();
    model.version = 2;
    auto version = tc::encode_metadata(model);
    assert(!version && has_error(version.error(), "metadata_version"));
    model = example();
    model.tensors[0].device = static_cast<tc::MetadataDevice>(42);
    auto device = tc::encode_metadata(model);
    assert(!device && has_error(device.error(), "unsupported_device"));
    model = example();
    model.nodes[0].inputs.push_back("missing");
    auto reference = tc::encode_metadata(model);
    assert(!reference && has_error(reference.error(), "unknown_tensor"));
    model = example();
    model.nodes[0].inputs.push_back("logits");
    auto cycle = tc::encode_metadata(model);
    assert(!cycle && has_error(cycle.error(), "node_order"));
    auto empty = tc::decode_metadata({});
    assert(!empty);
    auto encoded = tc::encode_metadata(example());
    assert(encoded);
    auto bytes = encoded->bytes();
    auto truncated = tc::decode_metadata(bytes.first(bytes.size() / 2));
    assert(!truncated);
    tc::MetadataLimits limits;
    limits.max_rank = 1;
    auto rank = tc::decode_metadata(bytes, limits);
    assert(!rank);
}

void describe_owned_tensor() {
    auto tensor = cx::tensor::Tensor::allocate(cx::tensor::DType::f32, {2, 3});
    assert(tensor);
    auto metadata = tc::describe_tensor("weight", *tensor);
    assert(metadata);
    assert(metadata->name == "weight");
    assert((metadata->shape == std::vector<std::uint64_t>{2, 3}));
    assert(!tc::describe_tensor("", *tensor));
}
} // namespace

int main() {
    owning_round_trip();
    shape_errors();
    format_errors();
    describe_owned_tensor();
}
