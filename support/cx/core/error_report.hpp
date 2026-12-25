#pragma once
// SPDX-License-Identifier: Apache-2.0

#include <cx/core/error_accumulation.hpp>
#include <cx/core/error_context.hpp>
#include <cx/core/result.hpp>

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace cx {

struct ReportLimits {
    std::size_t max_causes{16};
    std::size_t max_children{64};
    std::size_t max_fields{16};
    std::size_t max_side_effects{16};
    std::size_t max_depth{16};

    constexpr bool operator==(const ReportLimits &) const noexcept = default;
};

enum class SideEffectStatus : std::uint8_t {
    committed,
    partial,
    rolled_back,
    rollback_failed,
};

[[nodiscard]] std::string_view side_effect_status_name(SideEffectStatus status) noexcept;
[[nodiscard]] std::string_view context_key_name(ContextKey key) noexcept;

struct SideEffectRecord {
    std::string action;
    std::string target;
    SideEffectStatus status{SideEffectStatus::partial};
    std::string detail;

    bool operator==(const SideEffectRecord &) const noexcept = default;
};

using ErrorFieldValue =
    std::variant<std::monostate, bool, std::int64_t, std::uint64_t, double, std::string>;

struct ErrorField {
    std::string key;
    ErrorFieldValue value;

    bool operator==(const ErrorField &) const noexcept = default;
};

namespace detail {

template <std::size_t Cap>
[[nodiscard]] inline ErrorContext<Error>
normalize_context(const ErrorContext<Error, Cap> &source, bool &source_truncated) noexcept {
    ErrorContext<Error> target(source.cause());
    source_truncated = source.truncated();
    for (const ContextEntry &entry : source.frames()) {
        if (!target.push_context(entry)) {
            source_truncated = true;
        }
    }
    return target;
}

} // namespace detail

// Owning node in a user-visible cause chain, anchored to CX Core Error and ErrorContext.
struct ErrorCause {
    ErrorContext<Error> context;
    bool context_truncated{false};
    std::string source_operation;
    std::string message;

    explicit ErrorCause(Error error, std::string msg = {}, std::string op = {})
        : context(error), source_operation(std::move(op)), message(std::move(msg)) {}

    template <std::size_t Cap>
    explicit ErrorCause(const ErrorContext<Error, Cap> &ctx, std::string msg = {},
                        std::string op = {})
        : context(ctx.cause()), source_operation(std::move(op)), message(std::move(msg)) {
        // Normalize only after the truncation member has begun its lifetime.
        context = detail::normalize_context(ctx, context_truncated);
    }

    [[nodiscard]] const Error &error() const noexcept { return context.cause(); }
    [[nodiscard]] ErrorCode error_code() const noexcept { return context.cause().kind(); }
    [[nodiscard]] CoreOperation core_operation() const noexcept {
        return context.cause().operation_id();
    }
    [[nodiscard]] std::string_view code() const noexcept { return context.code(); }
    [[nodiscard]] std::string_view domain() const noexcept { return context.cause().domain(); }

    [[nodiscard]] std::string_view effective_operation() const noexcept {
        if (!source_operation.empty()) {
            return source_operation;
        }
        return context.cause().operation();
    }

    [[nodiscard]] bool truncated() const noexcept {
        return context.truncated() || context_truncated;
    }
};

// Owning structured error tree and diagnostic report built directly over
// cx::Error, cx::ErrorContext<Error>, and cx::ErrorAccumulator.
class ErrorReport {
    ErrorContext<Error> context_;
    bool source_context_truncated_{false};
    std::string source_operation_;
    std::string message_;
    std::string path_;
    ReportLimits limits_{};

    std::vector<ErrorCause> causes_;
    bool cause_chain_truncated_{false};
    std::size_t dropped_causes_{0};

    std::vector<ErrorField> fields_;
    bool fields_truncated_{false};
    std::size_t dropped_fields_{0};

    std::vector<SideEffectRecord> side_effects_;
    bool side_effects_truncated_{false};
    std::size_t dropped_side_effects_{0};

    std::vector<ErrorReport> children_;
    bool children_truncated_{false};
    std::size_t dropped_children_{0};

    void wrap_impl(ErrorContext<Error> outer_ctx, bool outer_ctx_truncated,
                   std::string_view outer_message, std::string_view outer_operation);
    [[nodiscard]] bool add_cause_impl(ErrorCause cause);
    [[nodiscard]] bool set_field_value(std::string_view key, ErrorFieldValue value);
    void append_formatted_tree(std::string &out, std::size_t indent) const;

  public:
    explicit ErrorReport(Error error, std::string_view message = {},
                         std::string_view source_operation = {}, std::string_view path = {},
                         ReportLimits limits = {});

    template <std::size_t Cap>
    explicit ErrorReport(const ErrorContext<Error, Cap> &ctx, std::string_view message = {},
                         std::string_view source_operation = {}, std::string_view path = {},
                         ReportLimits limits = {})
        : context_(ctx.cause()), source_operation_(source_operation), message_(message),
          path_(path), limits_(limits) {
        // Preserve source truncation even when all retained frames fit here.
        context_ = detail::normalize_context(ctx, source_context_truncated_);
    }

    [[nodiscard]] static std::optional<ErrorReport>
    from_accumulator(ErrorAccumulator &accumulator, Error summary_error,
                     std::string_view message = {}, std::string_view source_operation = {},
                     ReportLimits limits = {});

    [[nodiscard]] const ErrorContext<Error> &context() const & noexcept { return context_; }
    const ErrorContext<Error> &context() const && = delete;
    [[nodiscard]] const Error &error() const & noexcept { return context_.cause(); }
    const Error &error() const && = delete;
    [[nodiscard]] ErrorCode error_code() const noexcept { return context_.cause().kind(); }
    [[nodiscard]] CoreOperation core_operation() const noexcept {
        return context_.cause().operation_id();
    }
    [[nodiscard]] std::string_view code() const noexcept { return context_.code(); }
    [[nodiscard]] std::string_view domain() const noexcept { return context_.cause().domain(); }

    [[nodiscard]] std::string_view source_operation() const & noexcept;
    std::string_view source_operation() const && = delete;
    [[nodiscard]] std::string_view message() const & noexcept { return message_; }
    std::string_view message() const && = delete;
    [[nodiscard]] std::string_view path() const & noexcept { return path_; }
    std::string_view path() const && = delete;
    [[nodiscard]] const ReportLimits &limits() const & noexcept { return limits_; }
    const ReportLimits &limits() const && = delete;

    [[nodiscard]] bool context_truncated() const noexcept {
        return context_.truncated() || source_context_truncated_;
    }
    [[nodiscard]] bool push_context(ContextEntry entry) noexcept {
        return context_.push_context(entry);
    }

    void set_path(std::string_view path);
    void set_message(std::string_view message);
    void set_source_operation(std::string_view source_operation);

    void wrap(Error outer_error, std::string_view outer_message = {},
              std::string_view outer_operation = {});

    template <std::size_t Cap>
    void wrap(const ErrorContext<Error, Cap> &outer_ctx, std::string_view outer_message = {},
              std::string_view outer_operation = {}) {
        bool outer_truncated = false;
        auto normalized = detail::normalize_context(outer_ctx, outer_truncated);
        wrap_impl(std::move(normalized), outer_truncated, outer_message, outer_operation);
    }

    [[nodiscard]] bool add_cause(Error cause_error, std::string_view message = {},
                                 std::string_view source_operation = {});

    template <std::size_t Cap>
    [[nodiscard]] bool add_cause(const ErrorContext<Error, Cap> &cause_ctx,
                                 std::string_view message = {},
                                 std::string_view source_operation = {}) {
        return add_cause_impl(
            ErrorCause(cause_ctx, std::string(message), std::string(source_operation)));
    }

    [[nodiscard]] std::span<const ErrorCause> causes() const & noexcept { return causes_; }
    std::span<const ErrorCause> causes() const && = delete;
    [[nodiscard]] bool cause_chain_truncated() const noexcept { return cause_chain_truncated_; }
    [[nodiscard]] std::size_t dropped_causes() const noexcept { return dropped_causes_; }

    [[nodiscard]] bool set_field(std::string_view key, std::nullptr_t) {
        return set_field_value(key, std::monostate{});
    }

    [[nodiscard]] bool set_field(std::string_view key, bool value) {
        return set_field_value(key, ErrorFieldValue{std::in_place_type<bool>, value});
    }

    [[nodiscard]] bool set_field(std::string_view key, const char *value) {
        if (value == nullptr) {
            return set_field_value(key, std::monostate{});
        }
        return set_field_value(key, ErrorFieldValue{std::in_place_type<std::string>, value});
    }

    [[nodiscard]] bool set_field(std::string_view key, std::string_view value) {
        return set_field_value(key, ErrorFieldValue{std::in_place_type<std::string>, value});
    }

    [[nodiscard]] bool set_field(std::string_view key, std::string value) {
        return set_field_value(
            key, ErrorFieldValue{std::in_place_type<std::string>, std::move(value)});
    }

    [[nodiscard]] bool set_field(std::string_view key, ErrorFieldValue value) {
        return set_field_value(key, std::move(value));
    }

    template <std::signed_integral T>
    [[nodiscard]] bool set_field(std::string_view key, T value) {
        return set_field_value(key, ErrorFieldValue{std::in_place_type<std::int64_t>,
                                                    static_cast<std::int64_t>(value)});
    }

    template <std::unsigned_integral T>
        requires(!std::same_as<std::remove_cv_t<T>, bool>)
    [[nodiscard]] bool set_field(std::string_view key, T value) {
        return set_field_value(key, ErrorFieldValue{std::in_place_type<std::uint64_t>,
                                                    static_cast<std::uint64_t>(value)});
    }

    template <std::floating_point T>
    [[nodiscard]] bool set_field(std::string_view key, T value) {
        return set_field_value(
            key, ErrorFieldValue{std::in_place_type<double>, static_cast<double>(value)});
    }

    [[nodiscard]] std::span<const ErrorField> fields() const & noexcept { return fields_; }
    std::span<const ErrorField> fields() const && = delete;
    [[nodiscard]] const ErrorFieldValue *find_field(std::string_view key) const & noexcept;
    const ErrorFieldValue *find_field(std::string_view key) const && = delete;
    [[nodiscard]] bool fields_truncated() const noexcept { return fields_truncated_; }
    [[nodiscard]] std::size_t dropped_fields() const noexcept { return dropped_fields_; }

    [[nodiscard]] bool record_side_effect(SideEffectRecord record);
    [[nodiscard]] bool record_side_effect(std::string_view action, std::string_view target,
                                          SideEffectStatus status,
                                          std::string_view detail = {});
    [[nodiscard]] std::span<const SideEffectRecord> side_effects() const & noexcept {
        return side_effects_;
    }
    std::span<const SideEffectRecord> side_effects() const && = delete;
    [[nodiscard]] bool side_effects_truncated() const noexcept {
        return side_effects_truncated_;
    }
    [[nodiscard]] std::size_t dropped_side_effects() const noexcept {
        return dropped_side_effects_;
    }

    [[nodiscard]] bool add_child(std::string_view path, ErrorReport child);
    [[nodiscard]] bool add_child(std::string_view path, Error error,
                                 std::string_view message = {},
                                 std::string_view source_operation = {});

    template <std::size_t Cap>
    [[nodiscard]] bool add_child(std::string_view path, const ErrorContext<Error, Cap> &ctx,
                                 std::string_view message = {},
                                 std::string_view source_operation = {}) {
        return add_child(path, ErrorReport(ctx, message, source_operation, path, limits_));
    }

    template <class T>
    [[nodiscard]] bool add_result(std::string_view path, const Result<T> &result,
                                  std::string_view message = {},
                                  std::string_view source_operation = {}) {
        if (result) {
            return true;
        }
        return add_child(path, result.error(), message, source_operation);
    }

    [[nodiscard]] bool add_accumulated(ErrorAccumulator &accumulator);
    [[nodiscard]] std::span<const ErrorReport> children() const & noexcept { return children_; }
    std::span<const ErrorReport> children() const && = delete;
    [[nodiscard]] bool children_truncated() const noexcept { return children_truncated_; }
    [[nodiscard]] std::size_t dropped_children() const noexcept { return dropped_children_; }

    [[nodiscard]] std::size_t subtree_depth() const noexcept;
    [[nodiscard]] std::size_t total_errors() const noexcept;
    [[nodiscard]] bool has_truncation() const noexcept;

    [[nodiscard]] Error::FormatResult format_into(std::span<char> buffer) const noexcept;
    // Public-facing diagnostic: only fixed identifiers and status metadata.
    // No path, user message, operation override, context values or field/side
    // effect text is exposed. Writes a bounded prefix without allocating.
    [[nodiscard]] Error::FormatResult format_public_into(std::span<char> buffer) const noexcept;
    [[nodiscard]] std::string format_tree() const;
};

} // namespace cx
