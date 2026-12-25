// SPDX-License-Identifier: Apache-2.0
#include <cx/logging/file_sink.hpp>

#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <system_error>

namespace {
namespace fs = std::filesystem;
using namespace cx::logging;

class TempDirectory {
    fs::path path_;
public:
    TempDirectory() {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        const auto base = fs::temp_directory_path();
        for (unsigned i = 0; i < 1000; ++i) {
            auto candidate = base / ("cx-file-sink-" + std::to_string(stamp) + "-" + std::to_string(i));
            std::error_code ec;
            if (fs::create_directory(candidate, ec)) {
                path_ = std::move(candidate);
                return;
            }
        }
        throw std::runtime_error("Cannot create temporary directory");
    }
    ~TempDirectory() {
        std::error_code ec;
        if (!path_.empty()) fs::remove_all(path_, ec);
    }
    const fs::path& path() const { return path_; }
};

std::string read_file(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    assert(in.is_open());
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

Event event(std::uint64_t sequence, std::string message) {
    Event e{};
    e.sequence = sequence;
    e.category = "test";
    e.message = std::move(message);
    return e;
}

std::string line(const Event& e, Format format) {
    auto formatted = format_event(e, format);
    assert(formatted);
    return *formatted; // format_event already owns the single newline.
}

void append_test(const fs::path& dir) {
    const auto path = dir / "append.log";
    const auto first = event(1, "first");
    const auto second = event(2, "second");
    auto sink = FileSink::open(path);
    assert(sink);
    auto result = (*sink)->write(first);
    assert(result);
    result = (*sink)->flush();
    assert(result);
    sink->reset();
    sink = FileSink::open(path);
    assert(sink);
    result = (*sink)->write(second);
    assert(result);
    sink->reset();
    assert(read_file(path) == line(first, Format::text) + line(second, Format::text));
}

void rotation_test(const fs::path& dir) {
    const auto path = dir / "rotate.log";
    const auto first = event(1, "first");
    const auto second = event(2, "second");
    const auto third = event(3, "third");
    const auto a = line(first, Format::json_lines);
    const auto b = line(second, Format::json_lines);
    const auto c = line(third, Format::json_lines);
    const auto limit = std::max({a.size(), b.size(), c.size()});
    auto sink = FileSink::open(path, Format::json_lines, {limit, 2});
    assert(sink);
    auto result = (*sink)->write(first);
    assert(result);
    result = (*sink)->write(second);
    assert(result);
    result = (*sink)->write(third);
    assert(result);
    sink->reset();
    assert(read_file(path) == c);
    assert(read_file(dir / "rotate.log.1") == b);
    assert(read_file(dir / "rotate.log.2") == a);
    result = {}; // A fourth record evicts the oldest owned archive.
    sink = FileSink::open(path, Format::json_lines, {limit, 2});
    assert(sink);
    result = (*sink)->write(first);
    assert(result);
    sink->reset();
    assert(read_file(path) == a);
    assert(read_file(dir / "rotate.log.1") == c);
    assert(read_file(dir / "rotate.log.2") == b);
}

void oversized_test(const fs::path& dir) {
    auto sink = FileSink::open(dir / "large.log", Format::text, {8, 1});
    assert(sink);
    const auto large = event(1, std::string(4096, 'x'));
    const auto next = event(2, "next");
    auto result = (*sink)->write(large);
    assert(result);
    assert(!fs::exists(dir / "large.log.1"));
    result = (*sink)->write(next);
    assert(result);
    sink->reset();
    assert(read_file(dir / "large.log.1") == line(large, Format::text));
    assert(read_file(dir / "large.log") == line(next, Format::text));
}

void error_test(const fs::path& dir) {
    auto missing = FileSink::open(dir / "missing" / "log");
    assert(!missing && missing.error().code == ErrorCode::io);
    auto directory = FileSink::open(dir);
    assert(!directory);
    auto invalid = FileSink::open(dir / "invalid.log", Format::text, {10, 0});
    assert(!invalid && !fs::exists(dir / "invalid.log"));

    auto sink = FileSink::open(dir / "blocked.log", Format::text, {1, 1});
    assert(sink);
    const auto first = event(1, "first");
    const auto second = event(2, "second");
    auto result = (*sink)->write(first);
    assert(result);
    fs::create_directory(dir / "blocked.log.1");
    result = (*sink)->write(second);
    assert(!result && result.error().code == ErrorCode::io);
    assert(read_file(dir / "blocked.log") == line(first, Format::text));
    fs::remove(dir / "blocked.log.1");
    result = (*sink)->write(second);
    assert(result);
    result = (*sink)->flush();
    assert(result);
    sink->reset();
    assert(read_file(dir / "blocked.log.1") == line(first, Format::text));
    assert(read_file(dir / "blocked.log") == line(second, Format::text));
}
}

int main() {
    TempDirectory temp;
    append_test(temp.path());
    rotation_test(temp.path());
    oversized_test(temp.path());
    error_test(temp.path());
}
