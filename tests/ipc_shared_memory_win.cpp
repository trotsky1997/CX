// SPDX-License-Identifier: Apache-2.0
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <cx/ipc/shared_memory.hpp>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <utility>

namespace {
void require(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "SharedMemory test failed: %s\n", message);
        std::abort();
    }
}
}

int main() {
    using namespace cx::ipc;
    // Use a fresh logical name. Open only after this process creates it.
    const auto name = std::string("test-") + std::to_string(GetCurrentProcessId()) + "-" +
                      std::to_string(GetTickCount64());
    constexpr std::size_t length = 4096;
    auto created = SharedMemory::create(name, length);
    require(static_cast<bool>(created), "create");
    SharedMemory owner = std::move(*created);
    require(owner.valid() && owner.size() == length, "owner size");
    require(owner.access() == MappingAccess::read_write, "owner access");

    auto duplicate = SharedMemory::create(name, length);
    require(!duplicate && duplicate.error().code == ErrorCode::already_exists, "duplicate rejected");
    auto read = SharedMemory::open(name, 32, MappingAccess::read_only);
    auto write = SharedMemory::open(name, length, MappingAccess::read_write);
    require(static_cast<bool>(read) && static_cast<bool>(write), "open views");
    require(read->size() == 32 && read->bytes().size() == 32, "requested view length");
    auto denied = read->writable_bytes();
    require(!denied && denied.error().code == ErrorCode::permission, "read-only protection");

    auto writable = owner.writable_bytes();
    require(static_cast<bool>(writable), "owner writable view");
    (*writable)[0] = std::byte{0x42};
    require(read->bytes()[0] == std::byte{0x42}, "shared visibility");
    auto second = write->writable_bytes();
    require(static_cast<bool>(second), "second writable view");
    (*second)[1] = std::byte{0x73};
    require(owner.bytes()[1] == std::byte{0x73}, "write visibility");

    SharedMemory moved = std::move(owner);
    require(!owner.valid() && moved.valid(), "move construction");
    moved.close();
    require(!moved.valid() && moved.size() == 0, "close owner");
    require(read->bytes()[1] == std::byte{0x73}, "independent view lifetime");
    write->close();
    auto reopened = SharedMemory::open(name, length, MappingAccess::read_only);
    require(static_cast<bool>(reopened), "name survives while views exist");
    require(reopened->bytes()[0] == std::byte{0x42}, "reopened contents");
    read->close();
    reopened->close();
    auto gone = SharedMemory::open(name, length, MappingAccess::read_only);
    require(!gone && gone.error().code == ErrorCode::not_found, "name removed after last close");
    auto closed = moved.writable_bytes();
    require(!closed && closed.error().code == ErrorCode::closed, "closed access rejected");

    auto invalid = SharedMemory::create("bad/name", length);
    require(!invalid && invalid.error().code == ErrorCode::invalid_endpoint, "invalid name");
    auto zero = SharedMemory::create(name, 0);
    auto limited = SharedMemory::create(name, length, SharedMemoryOptions{16});
    require(!zero && !limited, "size limits");
    auto fresh = SharedMemory::create(name, length);
    require(static_cast<bool>(fresh), "name reusable after final close");
    require(fresh->bytes()[0] == std::byte{0}, "fresh pagefile contents");
    return 0;
}
#endif
