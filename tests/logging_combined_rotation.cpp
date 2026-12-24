// SPDX-License-Identifier: Apache-2.0
#include <cx/logging/combined_rotation.hpp>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <system_error>

namespace {
namespace fs = std::filesystem;
using namespace cx::logging;
using namespace std::chrono_literals;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

class Fixture {
    fs::path directory_;
public:
    Fixture() {
        const auto base = fs::temp_directory_path();
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        for (unsigned i = 0; i < 10000; ++i) {
            directory_ = base / ("cx-combined-rotation-" + std::to_string(stamp) + "-" + std::to_string(i));
            std::error_code ec;
            if (fs::create_directory(directory_, ec)) return;
            if (ec && ec != std::errc::file_exists)
                throw fs::filesystem_error("creating fixture", directory_, ec);
        }
        throw std::runtime_error("could not create fixture directory");
    }
    ~Fixture() {
        std::error_code ec;
        fs::remove_all(directory_, ec);
    }
    fs::path active() const { return directory_ / "events.log"; }
    fs::path archive(unsigned n) const {
        auto p = active();
        p += ".combined." + std::to_string(n);
        return p;
    }
};

std::string read_file(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    require(in.is_open(), "opening fixture file");
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

Event event_with(std::string message) {
    Event e{};
    e.category = "test";
    e.message = std::move(message);
    return e;
}

void test_combined_rotation() {
    Fixture f;
    // A pre-existing archive must survive both rotation and retention.
    {
        std::ofstream out(f.archive(1), std::ios::binary);
        out << "unrelated";
        require(static_cast<bool>(out), "writing existing archive");
    }
    auto now = std::chrono::steady_clock::time_point{};
    auto opened = CombinedRotationSink::open(f.active(), {1, 10s, 2}, Format::text,
                                             [&] { return now; });
    require(static_cast<bool>(opened), "opening combined sink");
    auto sink = opened.value();
    require(static_cast<bool>(sink->write(event_with("first"))), "writing first");
    require(static_cast<bool>(sink->write(event_with("second"))), "size rotation");
    require(read_file(f.archive(1)) == "unrelated", "existing archive changed");
    require(read_file(f.archive(2)).find("first") != std::string::npos, "first archive missing record");
    now += 10s;
    require(static_cast<bool>(sink->write(event_with("third"))), "combined threshold rotation");
    require(read_file(f.archive(3)).find("second") != std::string::npos, "second archive missing record");
    require(static_cast<bool>(sink->write(event_with("fourth"))), "retention rotation");
    require(!fs::exists(f.archive(2)), "old owned archive retained");
    require(fs::exists(f.archive(3)) && fs::exists(f.archive(4)), "recent archives removed");
    require(read_file(f.archive(1)) == "unrelated", "unowned archive removed");
    require(read_file(f.active()).find("fourth") != std::string::npos, "active record missing");
    require(static_cast<bool>(sink->close()), "closing");
    require(static_cast<bool>(sink->close()), "closing twice");
    require(!sink->write(event_with("closed")), "closed write accepted");
    require(!sink->flush(), "closed flush accepted");
    require(static_cast<bool>(sink->reopen()), "reopening");
    require(static_cast<bool>(sink->write(event_with("reopened"))), "writing reopened sink");
    require(fs::exists(f.archive(5)), "reopen lost rotation ownership or size");
    require(!fs::exists(f.archive(3)), "reopen lost retention ownership");
}

void test_time_and_size_disabled() {
    Fixture f;
    auto now = std::chrono::steady_clock::time_point{};
    auto opened = CombinedRotationSink::open(f.active(), {0, 5s, 1}, Format::text,
                                             [&] { return now; });
    require(static_cast<bool>(opened), "opening time-only sink");
    auto sink = opened.value();
    now += 20s;
    require(static_cast<bool>(sink->write(event_with("one"))), "first timed write");
    require(!fs::exists(f.archive(1)), "empty file archived");
    now += 4s;
    require(static_cast<bool>(sink->write(event_with("two"))), "write before deadline");
    require(!fs::exists(f.archive(1)), "early time rotation");
    now += 1s;
    require(static_cast<bool>(sink->write(event_with("three"))), "time rotation");
    const auto archived = read_file(f.archive(1));
    require(archived.find("one") != std::string::npos && archived.find("two") != std::string::npos,
            "time archive incomplete");
    require(read_file(f.active()).find("three") != std::string::npos, "time active missing");
}

void test_size_only_and_existing_file() {
    Fixture f;
    {
        std::ofstream out(f.active(), std::ios::binary);
        out << "existing";
        require(static_cast<bool>(out), "creating existing active file");
    }
    auto now = std::chrono::steady_clock::time_point{};
    auto opened = CombinedRotationSink::open(f.active(), {2, 0s, 1}, Format::text,
                                             [&] { return now; });
    require(static_cast<bool>(opened), "opening size-only sink");
    now += 24h;
    require(static_cast<bool>(opened.value()->write(event_with("oversized record"))), "size-only write");
    require(read_file(f.archive(1)) == "existing", "existing file not rotated intact");
    require(read_file(f.active()).find("oversized record") != std::string::npos, "record split");
}

void test_invalid_configuration_and_io() {
    Fixture f;
    require(!CombinedRotationSink::open(f.active(), {0, 0s, 1}), "disabled limits accepted");
    require(!CombinedRotationSink::open(f.active(), {1, -1s, 1}), "negative age accepted");
    require(!CombinedRotationSink::open(f.active(), {1, 0s, 0}), "zero retention accepted");
    require(!CombinedRotationSink::open(f.active() / "missing" / "log", {1, 0s, 1}),
            "missing parent accepted");
}

} // namespace

int main() {
    test_combined_rotation();
    test_time_and_size_disabled();
    test_size_only_and_existing_file();
    test_invalid_configuration_and_io();
}
