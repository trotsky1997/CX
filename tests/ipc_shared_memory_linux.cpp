// SPDX-License-Identifier: Apache-2.0
#include <cx/ipc/shared_memory.hpp>

#ifdef __linux__
#include <cassert>
#include <string>
#include <unistd.h>

namespace {

void shared_memory_linux_create_open_readonly_close() {
    const std::string name = "test-" + std::to_string(static_cast<unsigned long long>(::getpid()));
    auto created = cx::ipc::SharedMemory::create(name, 4096);
    assert(created);
    assert(created->valid());
    assert(created->size() == 4096);
    assert(created->access() == cx::ipc::MappingAccess::read_write);

    auto writable = created->writable_bytes();
    assert(writable);
    writable->front() = std::byte{0x5a};

    auto reader = cx::ipc::SharedMemory::open(name, 1024, cx::ipc::MappingAccess::read_only);
    assert(reader);
    assert(reader->size() == 1024);
    assert(reader->bytes().front() == std::byte{0x5a});
    assert(!reader->writable_bytes());

    auto writer = cx::ipc::SharedMemory::open(name, 4096, cx::ipc::MappingAccess::read_write);
    assert(writer);
    auto writer_bytes = writer->writable_bytes();
    assert(writer_bytes);
    writer_bytes->back() = std::byte{0x33};
    assert(created->bytes().back() == std::byte{0x33});

    reader->close();
    assert(!reader->valid());
    writer->close();
    assert(!writer->valid());
    created->close();
    assert(!created->valid());
    assert(!cx::ipc::SharedMemory::open(name, 1, cx::ipc::MappingAccess::read_only));
}

} // namespace

int main() {
    shared_memory_linux_create_open_readonly_close();
}
#endif
