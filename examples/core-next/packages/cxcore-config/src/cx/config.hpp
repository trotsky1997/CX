#pragma once
// SPDX-License-Identifier: Apache-2.0
// Optional model-backed configuration file API for ROADMAP 18.7.
// Kept independent from cx/core.hpp and cx/app.hpp so ordinary core,
// process, and environment users do not acquire cx-model, JSON, or
// filesystem dependencies.
#ifndef CX_CONFIG_BUILDING_MODULE
#include <cx/core/model.hpp>
#include <cx/fs/atomic.hpp>
#include <cx/fs/ref.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#endif

namespace cx {

enum class ConfigLoadErrorCode : std::uint8_t {
    content_error,
    validation_error,
};

enum class ConfigLoadOperation : std::uint8_t {
    read_text,
    validate_json,
};

// Typed configuration load failure retaining either the bounded filesystem
// ContentError or the full ordered cx::model::validation_error. Never echoes
// raw input bytes or path text.
class ConfigLoadError {
    std::variant<fs::ContentError, model::validation_error> cause_;

    explicit ConfigLoadError(fs::ContentError error) noexcept
        : cause_(std::in_place_type<fs::ContentError>, std::move(error)) {}

    explicit ConfigLoadError(model::validation_error error) noexcept
        : cause_(std::in_place_type<model::validation_error>, std::move(error)) {}

  public:
    ConfigLoadError() = delete;

    [[nodiscard]] static ConfigLoadError content_failure(fs::ContentError error) noexcept {
        return ConfigLoadError(std::move(error));
    }

    [[nodiscard]] static ConfigLoadError
    validation_failure(model::validation_error error) noexcept {
        return ConfigLoadError(std::move(error));
    }

    [[nodiscard]] constexpr ConfigLoadErrorCode kind() const noexcept {
        return std::holds_alternative<fs::ContentError>(cause_)
                   ? ConfigLoadErrorCode::content_error
                   : ConfigLoadErrorCode::validation_error;
    }

    [[nodiscard]] constexpr ConfigLoadOperation operation_id() const noexcept {
        return std::holds_alternative<fs::ContentError>(cause_)
                   ? ConfigLoadOperation::read_text
                   : ConfigLoadOperation::validate_json;
    }

    [[nodiscard]] constexpr std::string_view domain() const noexcept { return "cx.config"; }

    [[nodiscard]] constexpr std::string_view code() const noexcept {
        switch (kind()) {
        case ConfigLoadErrorCode::content_error:
            return "cx.config.load_content_failed";
        case ConfigLoadErrorCode::validation_error:
            return "cx.config.load_validation_failed";
        }
        return "cx.config.load_unknown";
    }

    [[nodiscard]] constexpr std::string_view operation() const noexcept {
        switch (operation_id()) {
        case ConfigLoadOperation::read_text:
            return "FileRef::text";
        case ConfigLoadOperation::validate_json:
            return "model::validate_json";
        }
        return "";
    }

    [[nodiscard]] constexpr const fs::ContentError *content_error() const noexcept {
        return std::get_if<fs::ContentError>(&cause_);
    }

    [[nodiscard]] constexpr const model::validation_error *validation_error() const noexcept {
        return std::get_if<model::validation_error>(&cause_);
    }
};

enum class ConfigSaveErrorCode : std::uint8_t {
    validation_error,
    invalid_text,
    write_error,
};

enum class ConfigSaveOperation : std::uint8_t {
    dump_json,
    check_text,
    write_atomic,
};

// Typed configuration save failure retaining model/serialization validation
// errors, UTF-8 text verification errors, or atomic write staging/commit
// errors. Never echoes raw configuration values or path text.
class ConfigSaveError {
    std::variant<model::validation_error, TextError, fs::AtomicWriteError> cause_;

    explicit ConfigSaveError(model::validation_error error) noexcept
        : cause_(std::in_place_type<model::validation_error>, std::move(error)) {}

    explicit ConfigSaveError(TextError error) noexcept
        : cause_(std::in_place_type<TextError>, std::move(error)) {}

    explicit ConfigSaveError(fs::AtomicWriteError error) noexcept
        : cause_(std::in_place_type<fs::AtomicWriteError>, std::move(error)) {}

  public:
    ConfigSaveError() = delete;

    [[nodiscard]] static ConfigSaveError
    validation_failure(model::validation_error error) noexcept {
        return ConfigSaveError(std::move(error));
    }

    [[nodiscard]] static ConfigSaveError text_failure(TextError error) noexcept {
        return ConfigSaveError(std::move(error));
    }

    [[nodiscard]] static ConfigSaveError write_failure(fs::AtomicWriteError error) noexcept {
        return ConfigSaveError(std::move(error));
    }

    [[nodiscard]] constexpr ConfigSaveErrorCode kind() const noexcept {
        if (std::holds_alternative<model::validation_error>(cause_))
            return ConfigSaveErrorCode::validation_error;
        if (std::holds_alternative<TextError>(cause_))
            return ConfigSaveErrorCode::invalid_text;
        return ConfigSaveErrorCode::write_error;
    }

    [[nodiscard]] constexpr ConfigSaveOperation operation_id() const noexcept {
        if (std::holds_alternative<model::validation_error>(cause_))
            return ConfigSaveOperation::dump_json;
        if (std::holds_alternative<TextError>(cause_))
            return ConfigSaveOperation::check_text;
        return ConfigSaveOperation::write_atomic;
    }

    [[nodiscard]] constexpr std::string_view domain() const noexcept { return "cx.config"; }

    [[nodiscard]] constexpr std::string_view code() const noexcept {
        switch (kind()) {
        case ConfigSaveErrorCode::validation_error:
            return "cx.config.save_validation_failed";
        case ConfigSaveErrorCode::invalid_text:
            return "cx.config.save_invalid_text";
        case ConfigSaveErrorCode::write_error:
            return "cx.config.save_write_failed";
        }
        return "cx.config.save_unknown";
    }

    [[nodiscard]] constexpr std::string_view operation() const noexcept {
        switch (operation_id()) {
        case ConfigSaveOperation::dump_json:
            return "model::dump_json";
        case ConfigSaveOperation::check_text:
            return "TextView::check";
        case ConfigSaveOperation::write_atomic:
            return "fs::write_atomic";
        }
        return "";
    }

    [[nodiscard]] constexpr const model::validation_error *validation_error() const noexcept {
        return std::get_if<model::validation_error>(&cause_);
    }

    [[nodiscard]] constexpr const TextError *text_error() const noexcept {
        return std::get_if<TextError>(&cause_);
    }

    [[nodiscard]] constexpr const fs::AtomicWriteError *write_error() const noexcept {
        return std::get_if<fs::AtomicWriteError>(&cause_);
    }
};

// Performs a bounded synchronous UTF-8 text read through source.text(options)
// and validates/decodes Model via cx::model::validate_json<Model>. Standard
// allocation exceptions (std::bad_alloc / std::length_error) propagate normally.
template <class Model>
[[nodiscard]] inline Result<Model, ConfigLoadError>
load_config(const fs::FileRef &source, io::ReadOptions options = {}) {
    auto text = source.text(options);
    if (!text)
        return std::unexpected(ConfigLoadError::content_failure(std::move(text.error())));

    model::options model_options{};
    model_options.max_bytes = options.max_bytes;
    auto parsed = model::validate_json<Model>(text->utf8(), model_options);
    if (!parsed)
        return std::unexpected(
            ConfigLoadError::validation_failure(std::move(parsed.error())));

    return std::move(*parsed);
}

// Serializes value to JSON text via cx::model::dump_json<Model>, checks UTF-8
// invariants via TextView::check, and atomically replaces target via
// cx::fs::write_atomic. Preserves model/serialization errors and atomic
// staging/flush/close/commit errors. Standard allocation exceptions propagate
// normally.
template <class Model>
[[nodiscard]] inline Result<fs::AtomicWriteReport, ConfigSaveError>
save_config_atomic(const Path &target, const Model &value) {
    auto dumped = model::dump_json<Model>(value);
    if (!dumped)
        return std::unexpected(
            ConfigSaveError::validation_failure(std::move(dumped.error())));

    const std::string &serialized = *dumped;
    auto checked_text = TextView::check(std::string_view(serialized));
    if (!checked_text)
        return std::unexpected(ConfigSaveError::text_failure(checked_text.error()));

    auto written = fs::write_atomic(target, *checked_text);
    if (!written)
        return std::unexpected(ConfigSaveError::write_failure(std::move(written.error())));

    return *written;
}

} // namespace cx
