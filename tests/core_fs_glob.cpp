#include <cx/fs/glob.hpp>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace {
using cx::Path;
using cx::TextView;
using namespace cx::fs;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

Path path_from_utf8(std::string_view value) {
    auto result = Path::from_utf8(value);
    if (!result) {
        std::cerr << "fixture path is not valid UTF-8\n";
        std::exit(2);
    }
    return std::move(*result);
}

void make_directory(const std::filesystem::path &path) {
    std::error_code ec;
    std::filesystem::create_directories(path, ec);
    if (ec) {
        std::cerr << "could not create fixture directory: " << ec.message() << '\n';
        std::exit(2);
    }
}

void make_file(const std::filesystem::path &path) {
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    if (ec) {
        std::cerr << "could not create fixture parent: " << ec.message() << '\n';
        std::exit(2);
    }
    std::ofstream stream(path, std::ios::binary);
    if (!stream) {
        std::cerr << "could not create fixture file\n";
        std::exit(2);
    }
    stream << "fixture\n";
}

std::vector<std::string> relative_results(const Path &root,
                                          const std::vector<Path> &paths) {
    std::vector<std::string> result;
    for (const auto &path : paths) {
        auto relative = Path::native(path.native().lexically_relative(root.native()));
        check(static_cast<bool>(relative), "returned path can be made relative to root");
        if (!relative) continue;
        auto text = relative->to_text();
        check(static_cast<bool>(text), "returned path has valid UTF-8 spelling");
        if (text) result.emplace_back(text->utf8());
    }
    return result;
}

void expect_matches(const Path &root, std::string_view pattern,
                    std::vector<std::string> expected) {
    auto text = cx::TextView::check(pattern);
    check(static_cast<bool>(text), "test pattern is valid UTF-8");
    if (!text) return;
    auto result = glob(root, *text);
    check(static_cast<bool>(result), "glob succeeds for valid pattern");
    if (!result) return;
    auto actual = relative_results(root, *result);
    check(actual == expected, "glob returns the expected paths in sorted order");
}

void expect_error(const Path &root, std::string_view pattern, GlobErrorCode code) {
    auto text = cx::TextView::check(pattern);
    check(static_cast<bool>(text), "error-test pattern is valid UTF-8");
    if (!text) return;
    auto result = glob(root, *text);
    check(!result, "glob rejects the requested pattern or limit");
    if (!result) check(result.error().code_id() == code, "glob reports the expected error code");
}
} // namespace

int main() {
    const auto unique = std::filesystem::temp_directory_path() /
        ("cx-fs-glob-test-" + std::to_string(
            std::filesystem::file_time_type::clock::now().time_since_epoch().count()));
    make_directory(unique);
    struct Cleanup {
        std::filesystem::path path;
        ~Cleanup() {
            std::error_code ec;
            std::filesystem::remove_all(path, ec);
        }
    } cleanup{unique};

    make_file(unique / "alpha.txt");
    make_file(unique / "beta.log");
    make_file(unique / "nested" / "gamma.txt");
    make_file(unique / "nested" / "deep" / "delta.txt");
    make_file(unique / ".hidden");

    auto root = Path::native(unique);
    check(static_cast<bool>(root), "fixture root is a valid native path");
    if (!root) return 2;

    expect_matches(*root, "alpha.txt", {"alpha.txt"});
    expect_matches(*root, "*.txt", {"alpha.txt"});
    expect_matches(*root, "nested/*.txt", {"nested/gamma.txt"});
    expect_matches(*root, "**/*.txt",
                   {"alpha.txt", "nested/deep/delta.txt", "nested/gamma.txt"});
    expect_matches(*root, "**", {".hidden", "alpha.txt", "beta.log", "nested",
                                  "nested/deep", "nested/deep/delta.txt", "nested/gamma.txt"});
    expect_matches(*root, "missing*", {});
    expect_error(*root, "nested/../alpha.txt", GlobErrorCode::invalid_segment);

    GlobOptions match_limited;
    match_limited.max_matches = 1;
    auto all = cx::TextView::check("**");
    check(static_cast<bool>(all), "limit pattern is valid UTF-8");
    if (all) {
        auto result = glob(*root, *all, match_limited);
        check(!result && result.error().code_id() == GlobErrorCode::match_limit,
              "match limit reports match_limit");
    }

    GlobOptions entry_limited;
    entry_limited.max_entries = 1;
    auto txt = cx::TextView::check("**/*.txt");
    if (txt) {
        auto result = glob(*root, *txt, entry_limited);
        check(!result && result.error().code_id() == GlobErrorCode::walk_error &&
                  result.error().has_fs_error() &&
                  result.error().fs_error().reason() == FsErrorCode::entry_limit,
              "walker entry limit is preserved as a filesystem error");
    }

    GlobOptions work_limited;
    work_limited.max_work = 1;
    if (txt) {
        auto result = glob(*root, *txt, work_limited);
        check(!result && result.error().code_id() == GlobErrorCode::work_limit,
              "work limit reports work_limit");
    }

    expect_error(*root, "../alpha.txt", GlobErrorCode::invalid_segment);
    expect_error(*root, "/alpha.txt", GlobErrorCode::rooted_pattern);
    expect_error(*root, "nested\\gamma.txt", GlobErrorCode::invalid_segment);

    if (failures != 0) std::cerr << failures << " glob assertion(s) failed\n";
    return failures == 0 ? 0 : 1;
}
