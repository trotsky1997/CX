// SPDX-License-Identifier: Apache-2.0
#include "model_capnp.hpp"
#include <cx/model/capnp_model.hpp>
#include <algorithm>
#include <limits>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace cx::tensor::capnp {
namespace {
namespace m = ::cx::model::impl;
namespace b = ::cx::model::capnp::binding_impl;
namespace w = ::cx::model::capnp::impl;

// ADL bindings use explicit ordinals and section offsets. Scalar offsets are bits,
// pointer offsets are pointer-section indices. All scalar defaults are zero.
constexpr auto cx_capnp_schema(std::type_identity<TensorMetadata>) {
    return b::wire_schema(w::StructLayout{1, 2},
        b::scalar_field<&TensorMetadata::dtype>(0, 0, m::field<&TensorMetadata::dtype>("dtype")),
        b::scalar_field<&TensorMetadata::device>(1, 16, m::field<&TensorMetadata::device>("device")),
        b::scalar_field<&TensorMetadata::encoding>(2, 32, m::field<&TensorMetadata::encoding>("encoding")),
        b::pointer_field<&TensorMetadata::name>(3, 0, m::field<&TensorMetadata::name>("name")),
        b::pointer_field<&TensorMetadata::shape>(4, 1, m::field<&TensorMetadata::shape>("shape")));
}

constexpr auto cx_capnp_schema(std::type_identity<NodeMetadata>) {
    return b::wire_schema(w::StructLayout{0, 4},
        b::pointer_field<&NodeMetadata::name>(0, 0, m::field<&NodeMetadata::name>("name")),
        b::pointer_field<&NodeMetadata::operation>(1, 1, m::field<&NodeMetadata::operation>("operation")),
        b::pointer_field<&NodeMetadata::inputs>(2, 2, m::field<&NodeMetadata::inputs>("inputs")),
        b::pointer_field<&NodeMetadata::outputs>(3, 3, m::field<&NodeMetadata::outputs>("outputs")));
}

constexpr auto cx_capnp_schema(std::type_identity<ModelMetadata>) {
    return b::wire_schema(w::StructLayout{1, 4},
        b::scalar_field<&ModelMetadata::version>(0, 0, m::field<&ModelMetadata::version>("version")),
        b::pointer_field<&ModelMetadata::name>(1, 0, m::field<&ModelMetadata::name>("name")),
        b::pointer_field<&ModelMetadata::tensors>(2, 1, m::field<&ModelMetadata::tensors>("tensors")),
        b::pointer_field<&ModelMetadata::nodes>(3, 2, m::field<&ModelMetadata::nodes>("nodes")),
        b::pointer_field<&ModelMetadata::outputs>(4, 3, m::field<&ModelMetadata::outputs>("outputs")));
}

void tensor_rules(const TensorMetadata& t, m::state& s, const MetadataLimits& limits) {
    auto error_at = [&](const char* field, const char* code, const char* message) {
        m::scope at(s, field);
        s.error(code, message);
    };
    if (t.name.empty()) error_at("name", "empty_name", "Tensor name must be nonempty");
    if (t.dtype != MetadataDType::f32)
        error_at("dtype", "unsupported_dtype", "Only f32 is supported");
    if (t.device != MetadataDevice::cpu)
        error_at("device", "unsupported_device", "Only CPU metadata is supported");
    if (t.encoding != MetadataEncoding::dense_row_major)
        error_at("encoding", "unsupported_encoding", "Only dense row-major encoding is supported");
    m::scope shape(s, "shape");
    if (t.shape.size() > limits.max_rank) {
        s.error("shape_rank", "Tensor rank exceeds the configured limit");
        return;
    }
    // Rank zero is a scalar. Dimensions must be positive.
    std::uint64_t bytes = sizeof(float);
    if (bytes > limits.max_tensor_bytes) {
        s.error("shape_bytes", "Tensor exceeds the configured byte limit");
        return;
    }
    for (std::size_t i = 0; i < t.shape.size(); ++i) {
        m::scope dim(s, i);
        const auto n = t.shape[i];
        if (!n) {
            s.error("shape_dimension", "Dimensions must be positive");
            return;
        }
        if (n > limits.max_tensor_bytes / bytes) {
            s.error("shape_bytes", "Tensor exceeds the configured byte limit");
            return;
        }
        bytes *= n;
    }
}

cx::model::result<void> validate(const ModelMetadata& model, MetadataLimits limits) {
    m::state s{};
    if (model.version != 1) {
        m::scope at(s, "version");
        s.error("metadata_version", "Unsupported metadata version");
    }
    if (model.name.empty()) {
        m::scope at(s, "name");
        s.error("empty_name", "Model name must be nonempty");
    }
    if (model.tensors.size() > limits.max_tensors || model.nodes.size() > limits.max_nodes) {
        s.error("collection_limit", "Model exceeds the configured record limits");
        return std::unexpected(std::move(s.failure));
    }
    std::unordered_set<std::string> names;
    {
        m::scope list(s, "tensors");
        for (std::size_t i = 0; i < model.tensors.size(); ++i) {
            m::scope item(s, i);
            const auto& t = model.tensors[i];
            tensor_rules(t, s, limits);
            if (!names.insert(t.name).second) {
                m::scope at(s, "name");
                s.error("duplicate_tensor", "Tensor names must be unique");
            }
        }
    }
    // A tensor without a producing node is an external input or a weight.
    std::unordered_map<std::string, std::size_t> producers;
    std::unordered_set<std::string> node_names;
    {
        m::scope list(s, "nodes");
        for (std::size_t i = 0; i < model.nodes.size(); ++i) {
            m::scope item(s, i);
            const auto& node = model.nodes[i];
            if (node.name.empty() || !node_names.insert(node.name).second) {
                m::scope at(s, "name");
                s.error("node_name", "Node names must be nonempty and unique");
            }
            if (node.operation.empty()) {
                m::scope at(s, "operation");
                s.error("empty_operation", "Operation must be nonempty");
            }
            m::scope outputs(s, "outputs");
            if (node.outputs.empty()) s.error("empty_outputs", "A node must produce a tensor");
            for (std::size_t j = 0; j < node.outputs.size(); ++j) {
                m::scope at(s, j);
                const auto& name = node.outputs[j];
                if (!names.contains(name)) s.error("unknown_tensor", "Unknown output tensor");
                if (!producers.emplace(name, i).second)
                    s.error("duplicate_producer", "A tensor may have only one producer");
            }
        }
    }
    {
        m::scope list(s, "nodes");
        for (std::size_t i = 0; i < model.nodes.size(); ++i) {
            m::scope item(s, i);
            m::scope inputs(s, "inputs");
            const auto& refs = model.nodes[i].inputs;
            for (std::size_t j = 0; j < refs.size(); ++j) {
                m::scope at(s, j);
                if (!names.contains(refs[j])) s.error("unknown_tensor", "Unknown input tensor");
                auto p = producers.find(refs[j]);
                if (p != producers.end() && p->second >= i)
                    s.error("node_order", "Inputs must precede their consumers");
            }
        }
    }
    {
        m::scope list(s, "outputs");
        for (std::size_t i = 0; i < model.outputs.size(); ++i) {
            m::scope at(s, i);
            if (!names.contains(model.outputs[i])) s.error("unknown_tensor", "Unknown model output");
        }
    }
    if (s.count) return std::unexpected(std::move(s.failure));
    return {};
}

b::CodecOptions codec_options(MetadataLimits limits) {
    b::CodecOptions options;
    options.model.max_bytes = limits.max_message_bytes;
    options.model.max_items = std::max({limits.max_tensors, limits.max_nodes, limits.max_rank});
    options.wire.max_message_bytes = limits.max_message_bytes;
    return options;
}
} // namespace

cx::model::result<TensorMetadata> describe_tensor(std::string name, const Tensor& tensor,
                                                  MetadataLimits limits) {
    m::state s{};
    if (tensor.dtype() != DType::f32) {
        s.error("unsupported_dtype", "Only f32 is supported");
        return std::unexpected(std::move(s.failure));
    }
    TensorMetadata t;
    t.name = std::move(name);
    for (auto d : tensor.shape()) t.shape.push_back(static_cast<std::uint64_t>(d));
    tensor_rules(t, s, limits);
    if (s.count) return std::unexpected(std::move(s.failure));
    return t;
}

cx::model::result<cx::Buffer> encode_metadata(const ModelMetadata& model, MetadataLimits limits) {
    auto valid = validate(model, limits);
    if (!valid) return std::unexpected(std::move(valid.error()));
    return b::encode_model(model, codec_options(limits));
}

cx::model::result<ModelMetadata> decode_metadata(cx::Bytes message, MetadataLimits limits) {
    auto model = b::decode_model<ModelMetadata>(message, codec_options(limits));
    if (!model) return std::unexpected(std::move(model.error()));
    auto valid = validate(*model, limits);
    if (!valid) return std::unexpected(std::move(valid.error()));
    return std::move(*model);
}

} // namespace cx::tensor::capnp
