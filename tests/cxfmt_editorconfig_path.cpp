// SPDX-License-Identifier: Apache-2.0
#include "../src/cxfmt_editorconfig_path.hpp"
#include "cxfmt_editorconfig.hpp"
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

    project.write("classes/.editorconfig", "root = true\n[src/**/test?.[ch]pp]\nindent_size = 6\n"
                                          "[src/**/test?.[!ch]pp]\nindent_size = 7\n");
    assert(style_for_file(project.root, "classes/src/a/test1.cpp", base).style.indent_width == 6);
    assert(style_for_file(project.root, "classes/src/a/test7.hpp", base).style.indent_width == 6);
    assert(style_for_file(project.root, "classes/src/a/test1.zpp", base).style.indent_width == 7);
    assert(style_for_file(project.root, "classes/src/a/other.cpp", base).style.indent_width == base.indent_width);
    assert(style_for_file(project.root, "classes/src/a/test1.cpp", base).ok());
    project.write("classes/.editorconfig", "[src/**/test?.[ch]pp] trailing\nindent_size=6\n");
    assert(!style_for_file(project.root, "classes/src/a/test1.cpp", base).ok());

    const std::string patterns = "[*.cpp]\nindent_size=6\n[/main.cpp]\nindent_size=7\n[src/*.cpp]\nindent_size=8\n";
    const auto config = cx::fmt::editorconfig::parse(patterns);
    assert(config.ok());
    const auto direct = [&](const char* path) {
        return cx::fmt::editorconfig::apply(config, path).properties.indent_size.value();
    };
    project.write("patterns/.editorconfig", "root=true\n" + patterns);
    for (const auto& path : {"main.cpp", "nested/main.cpp", "src/main.cpp", "src/nested/main.cpp"}) {
        const auto resolved = style_for_file(project.root, std::string("patterns/")+path, base);
        assert(resolved.ok() && resolved.style.indent_width == direct(path));
    }
    assert(direct("main.cpp") == 7);
    assert(direct("nested/main.cpp") == 6);
    assert(direct("src/main.cpp") == 8);
    assert(direct("src/nested/main.cpp") == 6);
    assert(!cx::fmt::editorconfig::apply(config, "nested/main.h").properties.indent_size);

    project.write("star/.editorconfig", "root = true\n[src/**/test.cpp]\nindent_size=6\n"
                                       "[**/main.cpp]\nindent_size=7\n");
    assert(style_for_file(project.root, "star/src/test.cpp", base).style.indent_width == 6);
    assert(style_for_file(project.root, "star/src/a/b/test.cpp", base).style.indent_width == 6);
    assert(style_for_file(project.root, "star/src/prefix-test.cpp", base).style.indent_width == base.indent_width);
    assert(style_for_file(project.root, "star/main.cpp", base).style.indent_width == 7);
    assert(style_for_file(project.root, "star/a/b/main.cpp", base).style.indent_width == 7);
    assert(style_for_file(project.root, "star/a/premain.cpp", base).style.indent_width == base.indent_width);

    // Creating symlinks can require elevated privileges on Windows.
    std::error_code ec;
    fs::create_directory_symlink(project.root / "lib", project.root / "alias", ec);
    if (!ec) assert(!style_for_file(project.root, "alias/other.cpp", base).ok());
    return 0;
}
