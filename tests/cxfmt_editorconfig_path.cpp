// SPDX-License-Identifier: Apache-2.0
#include "../src/cxfmt_editorconfig_path.hpp"
#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>

namespace {
namespace fs = std::filesystem;
using namespace cx::fmt;
using cx::fmt::editorconfig::style_for_file;

struct Project {
    fs::path root;
    Project() {
        auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        auto parent = fs::temp_directory_path();
        for (unsigned i = 0; i < 1000; ++i) {
            auto candidate = parent / ("cxfmt-editorconfig-" + std::to_string(stamp) + "-" + std::to_string(i));
            if (fs::create_directory(candidate)) { root = candidate; return; }
        }
        throw std::runtime_error("cannot create temporary project");
    }
    ~Project() { std::error_code ec; fs::remove_all(root, ec); }
    void write(const fs::path& name, const std::string& text) const {
        auto path = root / name;
        fs::create_directories(path.parent_path());
        std::ofstream out(path, std::ios::binary);
        out << text;
        if (!out) throw std::runtime_error("cannot write fixture");
    }
};
}

int main() {
    Project project;
    project.write(".editorconfig", "root = true\n[*]\nindent_style = space\nindent_size = 2\n"
                                  "end_of_line = lf\ninsert_final_newline = true\n"
                                  "max_line_length = 90\n[*.cpp]\nindent_size = 3\n");
    project.write("lib/.editorconfig", "[*.cpp]\nindent_style = tab\ntab_width = 8\n"
                                        "indent_size = tab\ninsert_final_newline = false\n"
                                        "[detail/*.cpp]\nend_of_line = crlf\nmax_line_length = off\n");
    project.write("lib/detail/.editorconfig", "[special.cpp]\nindent_size = 6\n");
    Style base;
    base.continuation_indent = 7;
    auto nested = style_for_file(project.root, "lib/detail/special.cpp", base);
    assert(nested.ok());
    assert(nested.style.use_tabs && nested.style.indent_width == 6);
    assert(nested.style.newline == Newline::crlf && !nested.style.final_newline);
    assert(nested.style.column_limit == 0 && nested.style.continuation_indent == 7);
    auto other = style_for_file(project.root, project.root / "lib/other.cpp", base);
    assert(other.ok() && other.style.indent_width == 8 && other.style.column_limit == 90);
    auto root_file = style_for_file(project.root, "main.cpp", base);
    assert(root_file.ok() && root_file.style.indent_width == 3 && !root_file.style.use_tabs);
    auto text_file = style_for_file(project.root, "lib/detail/readme.txt", base);
    assert(text_file.ok() && text_file.style.indent_width == 2 && text_file.style.final_newline);

    project.write("lib/detail/.editorconfig", "root = true\n[*.cpp]\nindent_size = 5\n");
    auto stopped = style_for_file(project.root, "lib/detail/special.cpp", base);
    assert(stopped.ok() && stopped.style.indent_width == 5 && !stopped.style.use_tabs);
    assert(stopped.style.column_limit == base.column_limit && stopped.style.newline == base.newline);

    project.write("lib/detail/.editorconfig", "root = true\n[*.cpp]\nindent_size = nope\n");
    auto invalid = style_for_file(project.root, "lib/detail/special.cpp", base);
    assert(!invalid.ok() && invalid.diagnostics.front().line == 3);
    assert(invalid.diagnostics.front().path == project.root / "lib/detail/.editorconfig");
    project.write("lib/detail/.editorconfig", std::string(1024 * 1024 + 1, 'x'));
    auto oversized = style_for_file(project.root, "lib/detail/special.cpp", base);
    assert(!oversized.ok());
    assert(!style_for_file(project.root, "../outside.cpp", base).ok());
    assert(!style_for_file(project.root, project.root.parent_path() / "outside.cpp", base).ok());

    // Creating symlinks can require elevated privileges on Windows.
    std::error_code ec;
    fs::create_directory_symlink(project.root / "lib", project.root / "alias", ec);
    if (!ec) assert(!style_for_file(project.root, "alias/other.cpp", base).ok());
    return 0;
}
