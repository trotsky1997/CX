// SPDX-License-Identifier: Apache-2.0

#include "../src/catalog_resume_cursor.hpp"

#include <limits>
#include <stdexcept>
#include <string>

namespace {
using namespace cx::upstream_native;

void check(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

template<class Exception, class Function>
void expect_throw(Function function) {
    try {
        function();
    } catch (const Exception&) {
        return;
    }
    throw std::runtime_error("expected exception was not thrown");
}

void roundtrip_and_resume() {
    CatalogResumeCursor cursor;
    cursor.bind("vcpkg", "snapshot-A");
    cursor.bind("conda", "snapshot-B");
    cursor.acknowledge_record("vcpkg");
    cursor.advance_page("vcpkg", 1);
    cursor.acknowledge_record("vcpkg");
    cursor.mark_failed("vcpkg", "invalid local record");
    cursor.finish("conda");

    const auto encoded = cursor.serialize();
    auto restored = CatalogResumeCursor::parse(encoded);
    check(restored.serialize() == encoded, "roundtrip mismatch");
    check(restored.state("vcpkg").page == 1, "page lost");
    check(restored.state("vcpkg").record == 1, "record lost");
    check(restored.state("vcpkg").failed, "failure lost");
    check(restored.state("conda").complete, "completion lost");
    expect_throw<std::invalid_argument>([&] { restored.resume("vcpkg", "other"); });
    expect_throw<std::logic_error>([&] { restored.acknowledge_record("vcpkg"); });
    restored.resume("vcpkg", "snapshot-A");
    restored.acknowledge_record("vcpkg");
    expect_throw<std::logic_error>([&] { restored.advance_page("vcpkg", 1); });
    restored.advance_page("vcpkg", 2);
    restored.finish("vcpkg");
    check(restored.state("vcpkg").page == 2, "resume did not advance");
    check(cursor.state("vcpkg").failed, "states must own independent values");
    expect_throw<std::logic_error>([&] { restored.acknowledge_record("conda"); });
}

void identity_and_validation() {
    CatalogResumeCursor cursor;
    cursor.bind("git", "one");
    cursor.acknowledge_record("git");
    cursor.bind("git", "one");
    check(cursor.state("git").record == 1, "bind erased position");
    expect_throw<std::invalid_argument>([&] { cursor.bind("git", "two"); });
    expect_throw<std::logic_error>([&] { cursor.finish("git"); });
    cursor.reset("git", "two");
    check(cursor.state("git").record == 0, "reset did not clear position");
    expect_throw<std::invalid_argument>([&] { cursor.bind("", "one"); });
    expect_throw<std::out_of_range>([&] { cursor.state("missing"); });

    auto value = cursor.to_json();
    value["version"] = 2;
    expect_throw<std::invalid_argument>([&] { CatalogResumeCursor::from_json(value); });
    value = cursor.to_json();
    value["providers"]["git"]["record"] = -1;
    expect_throw<std::invalid_argument>([&] { CatalogResumeCursor::from_json(value); });
    value = cursor.to_json();
    value["providers"]["git"]["failed"] = true;
    expect_throw<std::invalid_argument>([&] { CatalogResumeCursor::from_json(value); });
    value = cursor.to_json();
    value["providers"]["git"]["record"] = std::numeric_limits<std::uint64_t>::max();
    auto limit = CatalogResumeCursor::from_json(value);
    expect_throw<std::overflow_error>([&] { limit.acknowledge_record("git"); });
}
} // namespace

int main() {
    roundtrip_and_resume();
    identity_and_validation();
    return 0;
}
