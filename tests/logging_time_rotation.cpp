// SPDX-License-Identifier: Apache-2.0
#include <cx/logging/time_rotation.hpp>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <system_error>

namespace {
namespace fs = std::filesystem;
using namespace std::chrono_literals;
using namespace cx::logging;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

template<class T>
void require_ok(const Result<T>& result, const char* message) {
    require(static_cast<bool>(result), message);
}

class TemporaryDirectory {
    fs::path path_;
public:
    TemporaryDirectory() {
        const auto base = fs::temp_directory_path();
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        for (unsigned i = 0; i < 1000; ++i) {
            auto candidate = base / ("cx-time-rotation-" + std::to_string(stamp) + "-" + std::to_string(i));
            std::error_code ec;
            if (fs::create_directory(candidate, ec)) {
                path_ = std::move(candidate);
                return;
            }
            if (ec && ec != std::errc::file_exists)
                throw std::runtime_error("Cannot create test directory");
        }
        throw std::runtime_error("Cannot allocate test directory");
    }
    TemporaryDirectory(const TemporaryDirectory&) = delete;
    TemporaryDirectory& operator=(const TemporaryDirectory&) = delete;
    ~TemporaryDirectory() {
        if (!path_.empty()) {
            std::error_code ec;
            fs::remove_all(path_, ec);
        }
    }
    const fs::path& path() const { return path_; }
};

std::string read_file(const fs::path& path) {
    std::ifstream stream(path, std::ios::binary);
    require(static_cast<bool>(stream), "Cannot read test file");
    return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

void write_file(const fs::path& path, const std::string& contents) {
    std::ofstream stream(path, std::ios::binary);
    stream << contents;
    stream.close();
    require(static_cast<bool>(stream), "Cannot create test file");
}

fs::path archive(const fs::path& path, unsigned n) {
    auto result = path;
    result += ".time." + std::to_string(n);
    return result;
}

Event event(const char* message) {
    Event value;
    value.level = Level::info;
    value.category = "rotation-test";
    value.message = message;
    return value;
}

void test_rotation() {
    TemporaryDirectory dir;
    const auto path = dir.path() / "active.log";
    write_file(archive(path, 1), "unrelated");
    auto now = std::chrono::steady_clock::time_point{};
    auto opened = TimeRotationSink::open(path, 10s, 2, Format::text, [&] { return now; });
    require_ok(opened, "Open failed");
    auto sink = *opened;
    require_ok(sink->write(event("first-record")), "First write failed");
    now += 9s;
    require_ok(sink->write(event("before-deadline")), "Second write failed");
    require(!fs::exists(archive(path, 2)), "Rotated too early");
    now += 1s;
    require_ok(sink->write(event("second-generation")), "Boundary write failed");
    auto first = read_file(archive(path, 2));
    require(first.find("first-record") != std::string::npos, "Missing first record");
    require(first.find("before-deadline") != std::string::npos, "Missing pre-boundary record");
    require(first.find("second-generation") == std::string::npos, "Wrong generation");
    now += 10s;
    require_ok(sink->write(event("third-generation")), "Third generation failed");
    now += 10s;
    require_ok(sink->write(event("fourth-generation")), "Fourth generation failed");
    require(!fs::exists(archive(path, 2)), "Oldest owned archive retained");
    require(read_file(archive(path, 1)) == "unrelated", "Unowned archive changed");
    require(read_file(archive(path, 3)).find("second-generation") != std::string::npos,
            "Second generation missing");
    require(read_file(archive(path, 4)).find("third-generation") != std::string::npos,
            "Third generation missing");
    require(read_file(path).find("fourth-generation") != std::string::npos,
            "Active generation missing");
    require_ok(sink->flush(), "Flush failed");
    require_ok(sink->close(), "Close failed");
    require_ok(sink->close(), "Repeated close failed");
    auto rejected = sink->write(event("closed-record"));
    require(!rejected && rejected.error().code == ErrorCode::closed, "Closed write accepted");
    require(!sink->flush(), "Closed flush accepted");
    now += 100s;
    require_ok(sink->reopen(), "Reopen failed");
    require_ok(sink->write(event("after-reopen")), "Reopened write failed");
    require(!fs::exists(archive(path, 5)), "Reopen did not reset interval");
    require(read_file(path).find("after-reopen") != std::string::npos, "Reopened append missing");
    require_ok(sink->close(), "Final close failed");
}

void test_empty_and_existing_files() {
    TemporaryDirectory dir;
    const auto path = dir.path() / "existing.log";
    auto now = std::chrono::steady_clock::time_point{};
    auto opened = TimeRotationSink::open(path, 5s, 1, Format::json_lines, [&] { return now; });
    require_ok(opened, "Open empty file failed");
    now += 5s;
    require_ok((*opened)->write(event("first-json")), "Empty generation write failed");
    require(!fs::exists(archive(path, 1)), "Empty generation archived");
    now += 4s;
    require_ok((*opened)->write(event("second-json")), "JSON write failed");
    now += 1s;
    require_ok((*opened)->write(event("next-json")), "JSON rotation failed");
    const auto contents = read_file(archive(path, 1));
    require(contents.find("first-json") != std::string::npos &&
            contents.find("second-json") != std::string::npos, "JSON archive incomplete");
    require_ok((*opened)->close(), "Close failed");
    opened->reset();
    auto existing = TimeRotationSink::open(path, 5s, 1, Format::text, [&] { return now; });
    require_ok(existing, "Existing file open failed");
    now += 5s;
    require_ok((*existing)->write(event("new-session")), "Existing file rotation failed");
    require(fs::exists(archive(path, 1)), "Previous instance archive removed");
    require(read_file(archive(path, 2)).find("next-json") != std::string::npos,
            "Existing active content lost");
    require_ok((*existing)->close(), "Existing close failed");
}

void test_invalid_options() {
    TemporaryDirectory dir;
    const auto path = dir.path() / "invalid.log";
    require(!TimeRotationSink::open(path, 0s, 1), "Zero age accepted");
    require(!TimeRotationSink::open(path, -1s, 1), "Negative age accepted");
    require(!TimeRotationSink::open(path, 1s, 0), "Zero retention accepted");
    require(!TimeRotationSink::open({}, 1s, 1), "Empty path accepted");
    require(!TimeRotationSink::open(path, 1s, 1, static_cast<Format>(-1)),
            "Invalid format accepted");
    require(!fs::exists(path), "Invalid options created a file");
    require(!TimeRotationSink::open(dir.path(), 1s, 1), "Directory accepted as log");
}
}

int main() {
    try {
        test_rotation();
        test_empty_and_existing_files();
        test_invalid_options();
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
