// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_rpc_refs.hpp>

#include <cstdio>
#include <cstdlib>
#include <expected>
#include <limits>
#include <memory>
#include <stop_token>

namespace {
using namespace cx::model::capnp::rpc;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "Line %d: %s\n", line, expression);
        std::abort();
    }
}
#define CHECK(expr) check(static_cast<bool>(expr), #expr, __LINE__)

template<class T>
void check_error(const std::expected<T, Error>& result, ErrorCode code) {
    CHECK(!result);
    CHECK(result.error().code == code);
}

class TestCapability final : public Capability {
    int& destroyed_;
public:
    explicit TestCapability(int& destroyed) : destroyed_(destroyed) {}
    ~TestCapability() override { ++destroyed_; }
    std::expected<::cx::Buffer, Error> call(std::uint64_t, std::uint16_t,
        ::cx::Bytes, std::stop_token) override {
        return std::unexpected(Error{ErrorCode::unsupported_method, "No methods"});
    }
};

void lifecycle() {
    int destroyed = 0;
    CapabilityTable table(1);
    auto cap = table.insert(std::make_shared<TestCapability>(destroyed));
    CHECK(cap);
    CapabilityRefs refs(table, 1, 1);
    auto imported = refs.import_capability(0, *cap, 3);
    auto exported = refs.export_capability(0, *cap);
    CHECK(imported && exported);
    CHECK(refs.import_count() == 1 && refs.export_count() == 1);
    CHECK(refs.lookup(ReferenceDirection::import_, 0).value() == *imported);
    CHECK(refs.lookup(ReferenceDirection::export_, 0).value() == *exported);
    CHECK(refs.resolve(*imported).value() == *cap);
    CHECK(refs.reference_count(*imported).value() == 3);
    CHECK(table.release(*cap));
    CHECK(refs.retain(*imported, 2));
    CHECK(refs.reference_count(*imported).value() == 5);
    CHECK(refs.release(*imported, 4));
    CHECK(refs.release(*imported));
    CHECK(destroyed == 0);
    check_error(refs.resolve(*imported), ErrorCode::invalid_capability);
    CHECK(refs.resolve(*exported).value() == *cap);
    CHECK(refs.release(*exported));
    CHECK(destroyed == 1);
    check_error(table.resolve(*cap), ErrorCode::invalid_capability);
    CHECK(refs.import_count() == 0 && refs.export_count() == 0);
}

void bounds_and_generations() {
    int destroyed = 0;
    CapabilityTable table(2);
    auto first = table.insert(std::make_shared<TestCapability>(destroyed));
    CHECK(first);
    CapabilityRefs refs(table, 1, 0);
    check_error(refs.import_capability(7, *first, 0), ErrorCode::invalid_capability);
    check_error(refs.import_capability(7, CapabilityId{99, 1}), ErrorCode::invalid_capability);
    CHECK(refs.import_count() == 0);
    auto old = refs.import_capability(7, *first);
    CHECK(old);
    check_error(refs.import_capability(7, *first), ErrorCode::invalid_capability);
    check_error(refs.import_capability(8, *first), ErrorCode::limit);
    check_error(refs.export_capability(7, *first), ErrorCode::limit);
    check_error(refs.lookup(ReferenceDirection::import_, 8), ErrorCode::invalid_capability);
    check_error(refs.release(*old, 2), ErrorCode::invalid_capability);
    check_error(refs.release(*old, 0), ErrorCode::invalid_capability);
    check_error(refs.retain(*old, 0), ErrorCode::invalid_capability);
    CHECK(refs.reference_count(*old).value() == 1);
    CHECK(refs.release(*old));
    auto replacement = refs.import_capability(7, *first,
        std::numeric_limits<std::size_t>::max());
    CHECK(replacement);
    CHECK(replacement->generation != old->generation);
    check_error(refs.resolve(*old), ErrorCode::invalid_capability);
    check_error(refs.retain(*old), ErrorCode::invalid_capability);
    check_error(refs.release(*old), ErrorCode::invalid_capability);
    check_error(refs.retain(*replacement), ErrorCode::limit);
    CHECK(refs.reference_count(*replacement).value() == std::numeric_limits<std::size_t>::max());
    auto forged = *replacement;
    forged.direction = static_cast<ReferenceDirection>(99);
    check_error(refs.resolve(forged), ErrorCode::invalid_capability);
    check_error(refs.lookup(forged.direction, 7), ErrorCode::invalid_capability);
    refs.close();
    CHECK(table.resolve(*first));
    CHECK(table.release(*first));
    CHECK(destroyed == 1);
}

void table_generation_and_shutdown() {
    int destroyed = 0;
    CapabilityTable table(1);
    auto first = table.insert(std::make_shared<TestCapability>(destroyed));
    CHECK(first);
    {
        CapabilityRefs refs(table, 2, 2);
        auto ref = refs.export_capability(42, *first, 5);
        CHECK(ref);
        CHECK(table.release(*first));
        CHECK(destroyed == 0);
        refs.close();
        CHECK(refs.closed());
        CHECK(destroyed == 1);
        refs.close();
        check_error(refs.resolve(*ref), ErrorCode::closed);
        check_error(refs.release(*ref), ErrorCode::closed);
        check_error(refs.import_capability(1, *first), ErrorCode::closed);
    }
    auto second = table.insert(std::make_shared<TestCapability>(destroyed));
    CHECK(second);
    CHECK(second->slot == first->slot && second->generation != first->generation);
    {
        CapabilityRefs refs(table, 1, 1);
        check_error(refs.import_capability(1, *first), ErrorCode::invalid_capability);
        auto ref = refs.import_capability(1, *second);
        CHECK(ref);
        CHECK(table.release(*second));
        table.close();
        CHECK(destroyed == 2);
        check_error(refs.resolve(*ref), ErrorCode::closed);
        check_error(refs.retain(*ref), ErrorCode::closed);
        refs.close();
        CHECK(refs.import_count() == 0);
    }
}

void destructor_releases_bindings() {
    int destroyed = 0;
    CapabilityTable table(1);
    auto cap = table.insert(std::make_shared<TestCapability>(destroyed));
    CHECK(cap);
    {
        CapabilityRefs refs(table, 1, 1);
        CHECK(refs.import_capability(10, *cap, 100));
        CHECK(refs.export_capability(20, *cap, 200));
        CHECK(table.release(*cap));
        CHECK(destroyed == 0);
    }
    CHECK(destroyed == 1);
    check_error(table.resolve(*cap), ErrorCode::invalid_capability);
}
}

int main() {
    lifecycle();
    bounds_and_generations();
    table_generation_and_shutdown();
    destructor_releases_bindings();
}
