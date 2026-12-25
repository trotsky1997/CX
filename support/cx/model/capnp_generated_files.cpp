// SPDX-License-Identifier: Apache-2.0
#include "capnp_generated_files.hpp"

#include <algorithm>
#include <string_view>
#include <utility>

namespace cx::model::capnp::generated_files {
namespace {

std::expected<OutputOptions, Error> prepare_output(const OutputOptions& input) {
    const auto fail = [](std::string message) {
        return std::unexpected(Error{PlanningError{std::move(message)}});
    };
    if (input.source_identity.empty()) {
        return fail("Source identity must not be empty");
    }
    const std::string_view stem = input.stem;
    if (stem.empty() || stem.front() == '/' || stem.back() == '/') {
        return fail("Output stem must be a nonempty relative path");
    }
    // Reject platform-specific separators, drive names and embedded NULs.
    if (stem.find_first_of("\\:") != std::string_view::npos ||
        stem.find('\0') != std::string_view::npos) {
        return fail("Output stem must use POSIX-style path components");
    }
    std::string normalized;
    std::size_t start = 0;
    while (start < stem.size()) {
        const auto end = stem.find('/', start);
        const auto part = stem.substr(start, end == std::string_view::npos
                                                ? stem.size() - start : end - start);
        if (part == "..") {
            return fail("Output stem must not contain parent components");
        }
        if (!part.empty() && part != ".") {
            if (!normalized.empty()) normalized += '/';
            normalized.append(part);
        }
        if (end == std::string_view::npos) break;
        start = end + 1;
    }
    if (normalized.empty() || stem.substr(stem.find_last_of('/') == std::string_view::npos
                                            ? 0 : stem.find_last_of('/') + 1) == ".") {
        return fail("Output stem must end in a file name");
    }
    OutputOptions output = input;
    output.stem = std::move(normalized);
    auto& dependencies = output.dependencies;
    if (std::find(dependencies.begin(), dependencies.end(), std::string{}) != dependencies.end()) {
        return fail("Dependency identities must not be empty");
    }
    std::sort(dependencies.begin(), dependencies.end());
    dependencies.erase(std::unique(dependencies.begin(), dependencies.end()), dependencies.end());
    return output;
}

GeneratedFile make_file(const OutputOptions& output, SourceKind kind,
                        std::string_view extension, std::string source) {
    return {{kind, output.stem + std::string(extension), output.source_identity,
             output.dependencies}, std::move(source)};
}

} // namespace

std::expected<Files, Error> plan_schema(
    const schema::Document& document, const SchemaOptions& options) {
    if (!options.emit_header && options.module_name.empty()) {
        return std::unexpected(Error{PlanningError{"No schema output requested"}});
    }
    auto output = prepare_output(options.output);
    if (!output) return std::unexpected(std::move(output.error()));
    Files files;
    if (options.emit_header) {
        auto source = options.module_mode == schema::ModuleCodegenMode::bound
            ? schema::generate_bound_cpp(document, options.cpp_namespace, options.bound_options)
            : schema::generate_cpp(document, options.cpp_namespace);
        if (!source) return std::unexpected(Error{std::move(source.error())});
        files.push_back(make_file(*output, SourceKind::schema_header, ".hpp", std::move(*source)));
    }
    if (!options.module_name.empty()) {
        schema::ModuleCodegenOptions module{};
        module.module_name = options.module_name;
        module.cpp_namespace = options.cpp_namespace;
        module.mode = options.module_mode;
        module.bound_options = options.bound_options;
        auto source = schema::generate_module_cpp(document, module);
        if (!source) return std::unexpected(Error{std::move(source.error())});
        files.push_back(make_file(*output, SourceKind::schema_module, ".cppm", std::move(*source)));
    }
    return files;
}

std::expected<Files, Error> plan_interface(
    const interface_codegen::InterfaceModel::Document& document,
    const InterfaceOptions& options) {
    auto output = prepare_output(options.output);
    if (!output) return std::unexpected(std::move(output.error()));
    auto source = interface_codegen::generate(document, options.codegen);
    if (!source) return std::unexpected(Error{std::move(source.error())});
    Files files;
    files.push_back(make_file(*output, SourceKind::interface_header, ".interface.hpp", std::move(*source)));
    return files;
}

std::expected<Files, Error> plan_interface(
    const interface_codegen::InterfaceModel::Document& document,
    const schema::ImportSourceLoader& loader, const InterfaceOptions& options) {
    auto output = prepare_output(options.output);
    if (!output) return std::unexpected(std::move(output.error()));
    auto source = interface_codegen::generate(document, output->source_identity, loader, options.codegen);
    if (!source) return std::unexpected(Error{std::move(source.error())});
    Files files;
    files.push_back(make_file(*output, SourceKind::interface_header, ".interface.hpp", std::move(*source)));
    return files;
}

} // namespace cx::model::capnp::generated_files
