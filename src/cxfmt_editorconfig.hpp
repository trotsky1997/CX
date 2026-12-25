// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cx::fmt::editorconfig {
struct Diagnostic {
    std::size_t line = 1;
    std::string message;
};
struct Properties {
    // Assigned keys include explicit unset; an empty optional alone means neither.
    unsigned specified = 0;
    std::optional<bool> root;
    std::optional<bool> use_tabs;
    std::optional<unsigned> indent_size;
    std::optional<unsigned> tab_width;
    std::optional<std::string> end_of_line;
    std::optional<bool> insert_final_newline;
    std::optional<bool> trim_trailing_whitespace;
    std::optional<unsigned> max_line_length;
};
struct Section {
    std::string glob;
    std::size_t line = 1;
    Properties properties;
};
struct Document {
    Properties properties;
    std::vector<Section> sections;
    std::vector<Diagnostic> diagnostics;
    bool ok() const { return diagnostics.empty(); }
};
struct Applied {
    Properties properties;
    std::vector<Diagnostic> diagnostics;
    bool ok() const { return diagnostics.empty(); }
};

void overlay(Properties& to, const Properties& from);
// Parses the supported EditorConfig subset. Unsupported keys are ignored.
Document parse(std::string_view text);
// Applies global and matching section properties in source order. The logical
// path is relative, slash-separated, and does not trigger filesystem access.
Applied apply(const Document& document, std::string_view logical_relative_path);
Applied read_apply(std::string_view text, std::string_view logical_relative_path);
} // namespace cx::fmt::editorconfig
