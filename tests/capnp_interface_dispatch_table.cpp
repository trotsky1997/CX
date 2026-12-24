// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_interface_dispatch_table.hpp>

#include <array>
#include <cassert>
#include <cstdint>
#include <string>
#include <vector>

namespace {
using namespace cx::model::capnp;

interface_model::Method method(std::string name, std::uint16_t ordinal) {
    interface_model::Method result;
    result.name = std::move(name);
    result.ordinal = ordinal;
    return result;
}

interface_model::Interface interface(
    std::string name,
    std::vector<std::string> bases,
    std::vector<interface_model::Method> methods) {
    interface_model::Interface result;
    result.name = std::move(name);
    result.extends = std::move(bases);
    result.methods = std::move(methods);
    return result;
}

} // namespace

int main() {
    using namespace cx::model::capnp;
    using namespace cx::model::capnp::interface_dispatch;

    auto base = interface("Base", {}, {method("ping", 0)});
    auto child = interface("Child", {"Base"}, {method("reset", 0), method("read", 2)});
    interface_model::Document document;
    document.file_id = 0xabc;
    document.declaration = child;
    const std::array interfaces{base, child};

    auto built = build(document, interfaces);
    assert(built);
    assert(built->schema_id() == 0xabc);
    assert(built->root_name() == "Child");
    assert(built->entries().size() == 3);

    auto inherited = built->find("Base", 0);
    assert(inherited);
    assert((*inherited)->method.name == "ping");
    assert((*inherited)->schema_id == 0xabc);

    auto derived = built->find("Child", 0);
    assert(derived);
    assert((*derived)->method.name == "reset");

    auto unknown = built->find("Child", 7);
    assert(!unknown);
    assert(unknown.error().code == Error::Code::unknown_method);

    auto streaming = built->find("Child", 2, true);
    assert(!streaming);
    assert(streaming.error().code == Error::Code::unsupported_streaming);

    auto duplicate = interface("Child", {"Base"}, {method("reset", 0), method("reset", 1)});
    const std::array duplicate_interfaces{base, duplicate};
    document.declaration = duplicate;
    auto rejected = build(document, duplicate_interfaces);
    assert(!rejected);
    assert(rejected.error().code == Error::Code::duplicate_method);
}
