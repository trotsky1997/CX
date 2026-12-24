// SPDX-License-Identifier: Apache-2.0
#include "cxfmt_editorconfig_path.hpp"
#include "cxfmt_editorconfig.hpp"
#include <algorithm>
#include <cctype>
#include <fstream>
#include <limits>
#include <system_error>

namespace cx::fmt::editorconfig {
namespace {
namespace fs = std::filesystem;
constexpr std::uintmax_t read_limit = 1024 * 1024;

void overlay(Properties& to, const Properties& from) {
    if (from.use_tabs) to.use_tabs = from.use_tabs;
    if (from.indent_size) to.indent_size = from.indent_size;
    if (from.tab_width) to.tab_width = from.tab_width;
    if (from.end_of_line) to.end_of_line = from.end_of_line;
    if (from.insert_final_newline) to.insert_final_newline = from.insert_final_newline;
    if (from.trim_trailing_whitespace) to.trim_trailing_whitespace = from.trim_trailing_whitespace;
    if (from.max_line_length) to.max_line_length = from.max_line_length;
}

// Check each existing component without following symlinks. Missing suffixes
// are permitted for prospective files. This is a path-based check, so callers
// must keep the workspace stable while resolution is in progress.
bool safe_components(const fs::path& path, PathResult& result) {
    fs::path current;
    for (const auto& part : path) {
        current /= part;
        std::error_code ec;
        auto status = fs::symlink_status(current, ec);
        if (ec == std::errc::no_such_file_or_directory) continue;
        if (ec) {
            result.diagnostics.push_back({current, 1, ec.message()});
            return false;
        }
        if (fs::is_symlink(status)) {
            result.diagnostics.push_back({current, 1, "symlink is not permitted"});
            return false;
        }
    }
    return true;
}

bool has_parent(const fs::path& path) {
    for (const auto& part : path) if (part == "..") return true;
    return false;
}

bool within(const fs::path& root, const fs::path& file) {
    auto r = root.begin(), f = file.begin();
    for (; r != root.end(); ++r, ++f)
        if (f == file.end() || *r != *f) return false;
    return f != file.end();
}

bool read_config(const fs::path& path, std::string& text, PathResult& result) {
    std::error_code ec;
    auto size = fs::file_size(path, ec);
    if (ec || size > read_limit) {
        result.diagnostics.push_back({path, 1, ec ? ec.message() : "configuration exceeds 1 MiB"});
        return false;
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        result.diagnostics.push_back({path, 1, "cannot open configuration"});
        return false;
    }
    text.clear();
    char buffer[4096];
    while (in) {
        in.read(buffer, sizeof buffer);
        auto n = static_cast<std::size_t>(in.gcount());
        if (text.size() + n > read_limit) {
            result.diagnostics.push_back({path, 1, "configuration exceeds 1 MiB"});
            return false;
        }
        text.append(buffer, n);
    }
    if (in.bad() || !in.eof()) {
        result.diagnostics.push_back({path, 1, "cannot read configuration"});
        return false;
    }
    return true;
}

// The supplied parser represents both 'off' and an absent length as nullopt.
// Preserve the explicit value by replacing it with zero after parsing, using
// a positive marker during parsing. Likewise retain indent_size=tab.
std::string prepare(std::string_view input, unsigned& marker_count) {
    std::string out;
    marker_count = 0;
    for (std::size_t pos = 0; pos < input.size();) {
        auto end = input.find('\n', pos);
        if (end == std::string_view::npos) end = input.size();
        std::string line(input.substr(pos, end - pos));
        auto eq = line.find('=');
        if (eq != std::string::npos) {
            auto trim_lower = [](std::string s) {
                auto ws = [](unsigned char c) { return std::isspace(c) != 0; };
                while (!s.empty() && ws(s.back())) s.pop_back();
                std::size_t i = 0;
                while (i < s.size() && ws(s[i])) ++i;
                s.erase(0, i);
                for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                return s;
            };
            auto key = trim_lower(line.substr(0, eq));
            auto value = trim_lower(line.substr(eq + 1));
            if ((key == "max_line_length" && value == "off") ||
                (key == "indent_size" && value == "tab")) {
                line.resize(eq + 1);
                line += std::to_string(std::numeric_limits<unsigned>::max());
                ++marker_count;
            }
        }
        out += line;
        if (end == input.size()) break;
        out += '\n';
        pos = end + 1;
    }
    return out;
}

void apply_style(Style& style, const Properties& p) {
    if (p.use_tabs) style.use_tabs = *p.use_tabs;
    const auto marker = std::numeric_limits<unsigned>::max();
    if (p.indent_size) {
        if (*p.indent_size == marker) {
            if (p.tab_width) style.indent_width = *p.tab_width;
        } else style.indent_width = *p.indent_size;
    } else if (p.use_tabs && *p.use_tabs && p.tab_width) {
        style.indent_width = *p.tab_width;
    }
    if (p.end_of_line) {
        if (*p.end_of_line == "lf") style.newline = Newline::lf;
        else if (*p.end_of_line == "crlf") style.newline = Newline::crlf;
    }
    if (p.insert_final_newline) style.final_newline = *p.insert_final_newline;
    if (p.max_line_length) style.column_limit = *p.max_line_length == marker ? 0 : *p.max_line_length;
}
} // namespace

PathResult style_for_file(const fs::path& root, const fs::path& file, const Style& base) {
    PathResult result{base, {}};
    if (root.empty() || file.empty() || has_parent(root) || has_parent(file)) {
        result.diagnostics.push_back({file, 1, "empty path or parent component is not permitted"});
        return result;
    }
    std::error_code ec;
    auto absolute_root = fs::absolute(root, ec).lexically_normal();
    if (ec) {
        result.diagnostics.push_back({root, 1, ec.message()});
        return result;
    }
    auto absolute_file = (file.is_absolute() ? file : absolute_root / file).lexically_normal();
    if (!within(absolute_root, absolute_file)) {
        result.diagnostics.push_back({file, 1, "file is outside root"});
        return result;
    }
    if (!safe_components(absolute_file, result)) return result;
    auto root_status = fs::status(absolute_root, ec);
    if (ec || !fs::is_directory(root_status)) {
        result.diagnostics.push_back({absolute_root, 1, "root is not an accessible directory"});
        return result;
    }
    std::vector<std::pair<fs::path, Document>> configs;
    auto dir = absolute_file.parent_path();
    for (;;) {
        auto path = dir / ".editorconfig";
        auto status = fs::symlink_status(path, ec);
        if (ec && ec != std::errc::no_such_file_or_directory) {
            result.diagnostics.push_back({path, 1, ec.message()});
        } else if (!ec && fs::is_symlink(status)) {
            result.diagnostics.push_back({path, 1, "symlink is not permitted"});
        } else if (!ec && fs::is_regular_file(status)) {
            std::string content;
            if (read_config(path, content, result)) {
                unsigned markers = 0;
                auto document = parse(prepare(content, markers));
                for (const auto& d : document.diagnostics)
                    result.diagnostics.push_back({path, d.line, d.message});
                bool stop = document.properties.root.value_or(false);
                configs.emplace_back(path, std::move(document));
                if (stop) break;
            }
        }
        if (dir == absolute_root) break;
        dir = dir.parent_path();
    }
    Properties combined;
    for (auto it = configs.rbegin(); it != configs.rend(); ++it) {
        const auto relative = absolute_file.lexically_relative(it->first.parent_path()).generic_string();
        const auto basename = absolute_file.filename().generic_string();
        overlay(combined, it->second.properties);
        for (const auto& section : it->second.sections) {
            auto pattern = section.glob;
            bool anchored = !pattern.empty() && pattern.front() == '/';
            if (anchored) pattern.erase(0, 1);
            const auto& subject = !anchored && pattern.find('/') == std::string::npos ? basename : relative;
            Document single;
            auto copy = section;
            copy.glob = std::move(pattern);
            single.sections.push_back(std::move(copy));
            overlay(combined, apply(single, subject).properties);
        }
    }
    apply_style(result.style, combined);
    return result;
}
} // namespace cx::fmt::editorconfig
