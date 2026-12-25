// SPDX-License-Identifier: Apache-2.0

#include <cx/core/error_report.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <limits>
#include <system_error>

namespace cx {

namespace {

struct SpanWriter {
    std::span<char> output;
    std::size_t written{};
    std::size_t required{};

    void put(char c) noexcept {
        if (written < output.size()) {
            output[written++] = c;
        }
        if (required != std::numeric_limits<std::size_t>::max()) {
            ++required;
        }
    }

    void append(std::string_view s) noexcept {
        for (char c : s) {
            put(c);
        }
    }

    void uint64(std::uint64_t value) noexcept {
        char digits[20];
        std::size_t count = 0;
        do {
            digits[count++] = static_cast<char>('0' + value % 10);
            value /= 10;
        } while (value != 0);
        while (count != 0) {
            put(digits[--count]);
        }
    }
};

void append_indent(std::string &out, std::size_t indent) {
    out.append(indent * 2, ' ');
}

template <class T>
void append_numeric(std::string &out, T value) {
    std::array<char, 64> buf{};
    const auto result = std::to_chars(buf.data(), buf.data() + buf.size(), value);
    if (result.ec == std::errc{}) {
        out.append(buf.data(), static_cast<std::size_t>(result.ptr - buf.data()));
    }
}

void append_field_value(std::string &out, const ErrorFieldValue &value) {
    std::visit(
        [&out](const auto &v) {
            using V = std::decay_t<decltype(v)>;
            if constexpr (std::same_as<V, std::monostate>) {
                out.append("null");
            } else if constexpr (std::same_as<V, bool>) {
                out.append(v ? "true" : "false");
            } else if constexpr (std::same_as<V, std::int64_t> ||
                                 std::same_as<V, std::uint64_t> || std::same_as<V, double>) {
                append_numeric(out, v);
            } else if constexpr (std::same_as<V, std::string>) {
                out.push_back('"');
                out.append(v);
                out.push_back('"');
            }
        },
        value);
}

void append_context_frames(std::string &out, const ErrorContext<Error> &ctx, bool truncated) {
    const auto frames = ctx.frames();
    if (frames.empty() && !truncated) {
        return;
    }
    out.append(" [context: ");
    for (std::size_t i = 0; i < frames.size(); ++i) {
        if (i != 0) {
            out.append(", ");
        }
        out.append(context_key_name(frames[i].key));
        out.push_back('=');
        append_numeric(out, frames[i].value);
    }
    if (truncated) {
        if (!frames.empty()) {
            out.append(", ");
        }
        out.append("truncated");
    }
    out.push_back(']');
}

} // namespace

std::string_view side_effect_status_name(SideEffectStatus status) noexcept {
    switch (status) {
    case SideEffectStatus::committed:
        return "committed";
    case SideEffectStatus::partial:
        return "partial";
    case SideEffectStatus::rolled_back:
        return "rolled_back";
    case SideEffectStatus::rollback_failed:
        return "rollback_failed";
    }
    return "unknown";
}

std::string_view context_key_name(ContextKey key) noexcept {
    switch (key) {
    case ContextKey::operation:
        return "operation";
    case ContextKey::stage:
        return "stage";
    case ContextKey::byte_offset:
        return "byte_offset";
    case ContextKey::item_index:
        return "item_index";
    case ContextKey::limit:
        return "limit";
    case ContextKey::attempt:
        return "attempt";
    }
    return "unknown";
}

ErrorReport::ErrorReport(Error error, std::string_view message, std::string_view source_operation,
                         std::string_view path, ReportLimits limits)
    : context_(error), source_operation_(source_operation), message_(message), path_(path),
      limits_(limits) {}

std::optional<ErrorReport> ErrorReport::from_accumulator(ErrorAccumulator &accumulator,
                                                         Error summary_error,
                                                         std::string_view message,
                                                         std::string_view source_operation,
                                                         ReportLimits limits) {
    if (accumulator.empty()) {
        return std::nullopt;
    }
    ErrorReport report(summary_error, message, source_operation, {}, limits);
    (void)report.add_accumulated(accumulator);
    return report;
}

std::string_view ErrorReport::source_operation() const & noexcept {
    if (!source_operation_.empty()) {
        return source_operation_;
    }
    return context_.cause().operation();
}

void ErrorReport::set_path(std::string_view path) { path_.assign(path); }

void ErrorReport::set_message(std::string_view message) { message_.assign(message); }

void ErrorReport::set_source_operation(std::string_view source_operation) {
    source_operation_.assign(source_operation);
}

void ErrorReport::wrap(Error outer_error, std::string_view outer_message,
                       std::string_view outer_operation) {
    wrap_impl(ErrorContext<Error>(outer_error), false, outer_message, outer_operation);
}

void ErrorReport::wrap_impl(ErrorContext<Error> outer_ctx, bool outer_ctx_truncated,
                            std::string_view outer_message, std::string_view outer_operation) {
    ErrorCause previous(context_, std::move(message_), std::move(source_operation_));
    previous.context_truncated = previous.context_truncated || source_context_truncated_;

    context_ = std::move(outer_ctx);
    source_context_truncated_ = outer_ctx_truncated;
    message_.assign(outer_message);
    source_operation_.assign(outer_operation);

    if (limits_.max_causes == 0) {
        cause_chain_truncated_ = true;
        ++dropped_causes_;
        causes_.clear();
        return;
    }

    if (causes_.size() >= limits_.max_causes) {
        causes_.pop_back();
        cause_chain_truncated_ = true;
        ++dropped_causes_;
    }
    causes_.insert(causes_.begin(), std::move(previous));
}

bool ErrorReport::add_cause(Error cause_error, std::string_view message,
                            std::string_view source_operation) {
    return add_cause_impl(
        ErrorCause(cause_error, std::string(message), std::string(source_operation)));
}

bool ErrorReport::add_cause_impl(ErrorCause cause) {
    if (causes_.size() >= limits_.max_causes) {
        cause_chain_truncated_ = true;
        ++dropped_causes_;
        return false;
    }
    causes_.push_back(std::move(cause));
    return true;
}

bool ErrorReport::set_field_value(std::string_view key, ErrorFieldValue value) {
    for (auto &field : fields_) {
        if (field.key == key) {
            field.value = std::move(value);
            return true;
        }
    }
    if (fields_.size() >= limits_.max_fields) {
        fields_truncated_ = true;
        ++dropped_fields_;
        return false;
    }
    fields_.push_back(ErrorField{std::string(key), std::move(value)});
    return true;
}

const ErrorFieldValue *ErrorReport::find_field(std::string_view key) const & noexcept {
    for (const auto &field : fields_) {
        if (field.key == key) {
            return &field.value;
        }
    }
    return nullptr;
}

bool ErrorReport::record_side_effect(SideEffectRecord record) {
    if (side_effects_.size() >= limits_.max_side_effects) {
        side_effects_truncated_ = true;
        ++dropped_side_effects_;
        return false;
    }
    side_effects_.push_back(std::move(record));
    return true;
}

bool ErrorReport::record_side_effect(std::string_view action, std::string_view target,
                                     SideEffectStatus status, std::string_view detail) {
    return record_side_effect(SideEffectRecord{std::string(action), std::string(target), status,
                                               std::string(detail)});
}

bool ErrorReport::add_child(std::string_view path, ErrorReport child) {
    if (limits_.max_depth <= 1 || 1 + child.subtree_depth() > limits_.max_depth) {
        children_truncated_ = true;
        ++dropped_children_;
        return false;
    }
    if (children_.size() >= limits_.max_children) {
        children_truncated_ = true;
        ++dropped_children_;
        return false;
    }
    if (!path.empty()) {
        child.set_path(path);
    }
    children_.push_back(std::move(child));
    return true;
}

bool ErrorReport::add_child(std::string_view path, Error error, std::string_view message,
                            std::string_view source_operation) {
    return add_child(path, ErrorReport(error, message, source_operation, path, limits_));
}

bool ErrorReport::add_accumulated(ErrorAccumulator &accumulator) {
    bool all_added = true;
    for (const auto &entry : accumulator.errors()) {
        if (!add_child(entry.path, entry.error)) {
            all_added = false;
        }
    }
    return all_added;
}

std::size_t ErrorReport::subtree_depth() const noexcept {
    std::size_t max_child_depth = 0;
    for (const auto &child : children_) {
        max_child_depth = std::max(max_child_depth, child.subtree_depth());
    }
    return 1 + max_child_depth;
}

std::size_t ErrorReport::total_errors() const noexcept {
    std::size_t count = 1;
    for (const auto &child : children_) {
        count += child.total_errors();
    }
    return count;
}

bool ErrorReport::has_truncation() const noexcept {
    if (context_truncated() || cause_chain_truncated_ || fields_truncated_ ||
        side_effects_truncated_ || children_truncated_) {
        return true;
    }
    for (const auto &cause : causes_) {
        if (cause.truncated()) {
            return true;
        }
    }
    for (const auto &child : children_) {
        if (child.has_truncation()) {
            return true;
        }
    }
    return false;
}

Error::FormatResult ErrorReport::format_into(std::span<char> buffer) const noexcept {
    SpanWriter w{buffer};
    w.append(code());

    const auto op = source_operation();
    if (!op.empty()) {
        w.append(" [op=");
        w.append(op);
        w.put(']');
    }
    if (!path_.empty()) {
        w.append(" [path=");
        w.append(path_);
        w.put(']');
    }

    const auto frames = context_.frames();
    if (!frames.empty()) {
        w.append(" [");
        for (std::size_t i = 0; i < frames.size(); ++i) {
            if (i != 0) {
                w.append(", ");
            }
            w.append(context_key_name(frames[i].key));
            w.put('=');
            w.uint64(frames[i].value);
        }
        w.put(']');
    }

    if (!causes_.empty()) {
        w.append(" [causes=");
        w.uint64(causes_.size());
        w.put(']');
    }
    if (!children_.empty()) {
        w.append(" [children=");
        w.uint64(children_.size());
        w.put(']');
    }
    if (!fields_.empty()) {
        w.append(" [fields=");
        w.uint64(fields_.size());
        w.put(']');
    }
    if (!side_effects_.empty()) {
        w.append(" [side_effects=");
        w.uint64(side_effects_.size());
        w.put(']');
    }
    if (has_truncation()) {
        w.append(" [truncated]");
    }
    if (!message_.empty()) {
        w.append(": ");
        w.append(message_);
    }
    return {w.written, w.required};
}

Error::FormatResult ErrorReport::format_public_into(std::span<char> buffer) const noexcept {
    SpanWriter w{buffer};
    // Use only enum-derived identifiers. The report's strings, field values
    // and contextual numbers may contain caller-controlled data.
    auto emit = [&](auto&& visit, const ErrorReport& node) noexcept -> void {
        w.append(node.code());
        const auto operation = node.error().operation();
        if (!operation.empty()) { w.append(" [op=");w.append(operation);w.put(']'); }
        if (node.has_truncation()) w.append(" [truncated]");
        w.put('\n');
        for (const auto& item : node.side_effects_) {
            w.append("effect ");w.append(side_effect_status_name(item.status));w.put('\n');
        }
        for (const auto& cause : node.causes_) {
            w.append("cause ");w.append(cause.error().code());
            if (cause.truncated()) w.append(" [truncated]");
            w.put('\n');
        }
        for (const auto& child : node.children_) {
            w.append("child ");visit(visit,child);
        }
    };
    emit(emit,*this);
    return {w.written,w.required};
}

void ErrorReport::append_formatted_tree(std::string &out, std::size_t indent) const {
    append_indent(out, indent);
    if (!path_.empty()) {
        out.push_back('[');
        out.append(path_);
        out.append("] ");
    }
    out.append(code());

    const auto op = source_operation();
    if (!op.empty()) {
        out.append(" (op=");
        out.append(op);
        out.push_back(')');
    }
    append_context_frames(out, context_, context_truncated());
    if (!message_.empty()) {
        out.append(": ");
        out.append(message_);
    }
    out.push_back('\n');

    if (!fields_.empty() || fields_truncated_) {
        append_indent(out, indent + 1);
        out.append("fields:");
        if (fields_truncated_) {
            out.append(" [truncated dropped=");
            append_numeric(out, dropped_fields_);
            out.push_back(']');
        }
        out.push_back('\n');
        for (const auto &field : fields_) {
            append_indent(out, indent + 2);
            out.append(field.key);
            out.append(" = ");
            append_field_value(out, field.value);
            out.push_back('\n');
        }
    }

    if (!side_effects_.empty() || side_effects_truncated_) {
        append_indent(out, indent + 1);
        out.append("side_effects:");
        if (side_effects_truncated_) {
            out.append(" [truncated dropped=");
            append_numeric(out, dropped_side_effects_);
            out.push_back(']');
        }
        out.push_back('\n');
        for (const auto &effect : side_effects_) {
            append_indent(out, indent + 2);
            out.push_back('[');
            out.append(side_effect_status_name(effect.status));
            out.append("] ");
            out.append(effect.action);
            if (!effect.target.empty()) {
                out.push_back(' ');
                out.append(effect.target);
            }
            if (!effect.detail.empty()) {
                out.append(" - ");
                out.append(effect.detail);
            }
            out.push_back('\n');
        }
    }

    if (!causes_.empty() || cause_chain_truncated_) {
        append_indent(out, indent + 1);
        out.append("causes:");
        if (cause_chain_truncated_) {
            out.append(" [truncated dropped=");
            append_numeric(out, dropped_causes_);
            out.push_back(']');
        }
        out.push_back('\n');
        for (std::size_t i = 0; i < causes_.size(); ++i) {
            const auto &cause = causes_[i];
            append_indent(out, indent + 2);
            append_numeric(out, i);
            out.append(": ");
            out.append(cause.code());
            const auto cause_op = cause.effective_operation();
            if (!cause_op.empty()) {
                out.append(" (op=");
                out.append(cause_op);
                out.push_back(')');
            }
            append_context_frames(out, cause.context, cause.truncated());
            if (!cause.message.empty()) {
                out.append(": ");
                out.append(cause.message);
            }
            out.push_back('\n');
        }
    }

    if (!children_.empty() || children_truncated_) {
        append_indent(out, indent + 1);
        out.append("children:");
        if (children_truncated_) {
            out.append(" [truncated dropped=");
            append_numeric(out, dropped_children_);
            out.push_back(']');
        }
        out.push_back('\n');
        for (const auto &child : children_) {
            child.append_formatted_tree(out, indent + 2);
        }
    }
}

std::string ErrorReport::format_tree() const {
    std::string out;
    append_formatted_tree(out, 0);
    return out;
}

} // namespace cx
