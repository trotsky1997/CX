// SPDX-License-Identifier: Apache-2.0
#include "capnp_rpc_wire_target.hpp"

namespace cx::model::capnp::rpc::standard {
namespace {

constexpr wire::StructLayout target_layout{1, 1};
constexpr wire::StructLayout promised_answer_layout{1, 1};
constexpr wire::StructLayout transform_op_layout{1, 0};
constexpr std::uint64_t target_discriminant_bit = 32;
constexpr std::uint64_t target_imported_id_bit = 0;
constexpr std::uint64_t answer_question_id_bit = 0;
constexpr std::uint64_t op_tag_bit = 0;
constexpr std::uint64_t op_pointer_index_bit = 16;
constexpr std::uint16_t imported_tag = 0;
constexpr std::uint16_t promised_answer_tag = 1;
constexpr std::uint16_t noop_tag = 0;
constexpr std::uint16_t get_pointer_field_tag = 1;

wire::Error invalid_layout(wire::Position position, std::string_view message) {
    return wire::Error{wire::ErrorCode::invalid_layout, position, message};
}

wire::Error invalid_value(wire::Position position, std::string_view message) {
    return wire::Error{wire::ErrorCode::invalid_value, position, message};
}

} // namespace

wire::Result<void> encode_promised_answer(
    wire::PointerBuilder answer, std::uint32_t question_id,
    const std::vector<std::uint16_t>& pointer_fields) {
    if (pointer_fields.size() > wire::Limits{}.max_list_elements) {
        return std::unexpected(wire::Error{
            wire::ErrorCode::limit, {}, "Promised-answer transform exceeds list limit"});
    }

    auto object = answer.init_struct(promised_answer_layout);
    if (!object) return std::unexpected(object.error());
    auto question = object->set_scalar<std::uint32_t>(answer_question_id_bit, question_id);
    if (!question) return std::unexpected(question.error());

    auto transform_ptr = object->pointer(0);
    if (!transform_ptr) return std::unexpected(transform_ptr.error());
    const std::size_t op_count = pointer_fields.empty() ? 1 : pointer_fields.size();
    auto transform = transform_ptr->init_struct_list(transform_op_layout, op_count);
    if (!transform) return std::unexpected(transform.error());

    for (std::size_t i = 0; i < op_count; ++i) {
        auto op = transform->structure(i);
        if (!op) return std::unexpected(op.error());
        if (pointer_fields.empty()) {
            auto tag = op->set_scalar<std::uint16_t>(op_tag_bit, noop_tag);
            if (!tag) return std::unexpected(tag.error());
        } else {
            auto tag = op->set_scalar<std::uint16_t>(op_tag_bit, get_pointer_field_tag);
            if (!tag) return std::unexpected(tag.error());
            auto index = op->set_scalar<std::uint16_t>(op_pointer_index_bit, pointer_fields[i]);
            if (!index) return std::unexpected(index.error());
        }
    }
    return {};
}

wire::Result<Target> decode_promised_answer(wire::PointerReader answer) {
    auto object = answer.as_struct();
    if (!object) return std::unexpected(object.error());
    if (object->layout().data_words < promised_answer_layout.data_words ||
        object->layout().pointer_count < promised_answer_layout.pointer_count) {
        return std::unexpected(invalid_layout(answer.position(), "PromisedAnswer has an undersized layout"));
    }
    auto question = object->scalar<std::uint32_t>(answer_question_id_bit);
    if (!question) return std::unexpected(question.error());

    Target result;
    result.kind = TargetKind::promised_answer;
    result.id = *question;
    auto transform_ptr = object->pointer(0);
    if (transform_ptr.is_null()) return result;
    auto transform = transform_ptr.as_list();
    if (!transform) return std::unexpected(transform.error());
    if (transform->element_size() != wire::ElementSize::composite) {
        return std::unexpected(wire::Error{wire::ErrorCode::wrong_kind, transform_ptr.position(),
                                            "PromisedAnswer transform must be a composite list"});
    }
    if (transform->size() > wire::Limits{}.max_list_elements) {
        return std::unexpected(wire::Error{wire::ErrorCode::limit, transform->position(),
                                            "Promised-answer transform exceeds list limit"});
    }
    for (std::size_t i = 0; i < transform->size(); ++i) {
        auto op = transform->structure(i);
        if (!op) return std::unexpected(op.error());
        if (op->layout().data_words < transform_op_layout.data_words) {
            return std::unexpected(invalid_layout(op->position(), "Transform Op has an undersized layout"));
        }
        auto tag = op->scalar<std::uint16_t>(op_tag_bit);
        if (!tag) return std::unexpected(tag.error());
        if (*tag == noop_tag) {
            if (transform->size() != 1 || i != 0) {
                return std::unexpected(invalid_value(op->position(), "No-op must be the only transform operation"));
            }
            continue;
        }
        if (*tag != get_pointer_field_tag) {
            return std::unexpected(wire::Error{wire::ErrorCode::invalid_value, op->position(),
                                                "Unsupported promised-answer transform opcode"});
        }
        auto index = op->scalar<std::uint16_t>(op_pointer_index_bit);
        if (!index) return std::unexpected(index.error());
        result.pointer_fields.push_back(*index);
    }
    return result;
}

wire::Result<void> encode_target(wire::PointerBuilder target, const Target& value) {
    auto object = target.init_struct(target_layout);
    if (!object) return std::unexpected(object.error());
    switch (value.kind) {
    case TargetKind::imported: {
        if (!value.pointer_fields.empty()) {
            return std::unexpected(invalid_value({}, "Imported target cannot have a promised-answer transform"));
        }
        auto id = object->set_scalar<std::uint32_t>(target_imported_id_bit, value.id);
        if (!id) return std::unexpected(id.error());
        return object->set_scalar<std::uint16_t>(target_discriminant_bit, imported_tag);
    }
    case TargetKind::promised_answer: {
        auto tag = object->set_scalar<std::uint16_t>(target_discriminant_bit, promised_answer_tag);
        if (!tag) return std::unexpected(tag.error());
        auto promised = object->pointer(0);
        if (!promised) return std::unexpected(promised.error());
        return encode_promised_answer(*promised, value.id, value.pointer_fields);
    }
    }
    return std::unexpected(invalid_value({}, "Unknown target kind"));
}

wire::Result<Target> decode_target(wire::PointerReader target) {
    auto object = target.as_struct();
    if (!object) return std::unexpected(object.error());
    if (object->layout().data_words < target_layout.data_words ||
        object->layout().pointer_count < target_layout.pointer_count) {
        return std::unexpected(invalid_layout(target.position(), "MessageTarget has an undersized layout"));
    }
    auto tag = object->scalar<std::uint16_t>(target_discriminant_bit);
    if (!tag) return std::unexpected(tag.error());
    if (*tag == imported_tag) {
        auto id = object->scalar<std::uint32_t>(target_imported_id_bit);
        if (!id) return std::unexpected(id.error());
        Target result;
        result.kind = TargetKind::imported;
        result.id = *id;
        return result;
    }
    if (*tag == promised_answer_tag) {
        auto promised = object->pointer(0);
        return decode_promised_answer(promised);
    }
    return std::unexpected(wire::Error{wire::ErrorCode::invalid_value, target.position(),
                                        "Unknown MessageTarget discriminant"});
}

} // namespace cx::model::capnp::rpc::standard
