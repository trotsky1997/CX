// SPDX-License-Identifier: Apache-2.0
#include "cps_native_resource_report.hpp"

#include <cassert>

using namespace cx;

namespace {

using namespace cx::cps;

PackageResourceDelivery make_delivery(const string& package, const string& component,
                                      const string& target, const string& configuration) {
    PackageResourceDelivery delivery;
    delivery.binding.package = package;
    delivery.binding.component = component;
    delivery.binding.node = target + "-node";
    delivery.binding.target = target;
    delivery.binding.source_configuration = "dev";
    delivery.binding.configuration = configuration;
    delivery.binding.staged_root = Path("stage") / target;
    delivery.binding.destination = Path("share") / component;
    delivery.state = ResourceDeliveryState::complete;
    return delivery;
}

void preserves_owned_deliveries() {
    auto delivery = make_delivery("pkg", "app", "runner", "Debug");
    delivery.copies.push_back({Path("stage/runner/a.txt"), Path("share/app/a.txt"),
                               Path("assets/a.txt")});
    delivery.copies.push_back({Path("stage/runner/b.txt"), Path("share/app/b.txt"),
                               Path("assets/b.txt")});
    auto unavailable = make_delivery("pkg", "other", "other-runner", "Release");
    unavailable.state = ResourceDeliveryState::unavailable;
    unavailable.diagnostic = "resource report unavailable";

    std::vector<PackageResourceDelivery> input{delivery, unavailable};
    auto report = native_resource_report(input);
    input[0].copies.clear();
    const auto& saved = report.components.at({"pkg", "app"}).at(0);
    assert(saved.binding.node == "runner-node");
    assert(saved.binding.target == "runner");
    assert(saved.binding.source_configuration == "dev");
    assert(saved.binding.configuration == "Debug");
    assert(saved.binding.staged_root == Path("stage/runner"));
    assert(saved.binding.destination == Path("share/app"));
    assert(saved.state == ResourceDeliveryState::complete);
    assert(saved.copies.size() == 2);
    assert(saved.copies[0].source == Path("stage/runner/a.txt"));
    assert(saved.copies[0].destination == Path("share/app/a.txt"));
    assert(saved.copies[0].original_source == Path("assets/a.txt"));
    assert(saved.copies[1].original_source == Path("assets/b.txt"));
    const auto& missing = report.components.at({"pkg", "other"}).at(0);
    assert(missing.state == ResourceDeliveryState::unavailable);
    assert(missing.diagnostic == "resource report unavailable");
    assert(missing.copies.empty());
    assert(report.collisions.empty());
}

void reports_collisions_without_dropping_copies() {
    auto first = make_delivery("pkg", "app", "runner", "Debug");
    first.copies.push_back({Path("stage/a"), Path("share/app/file"), Path("src/a")});
    first.copies.push_back({Path("stage/b"), Path("share/app/./file"), Path("src/b")});
    auto second = make_delivery("pkg", "other", "tool", "Release");
    second.copies.push_back({Path("stage/c"), Path("share/app/file"), Path("src/c")});
    auto separate = make_delivery("another", "app", "runner", "Debug");
    separate.copies.push_back({Path("stage/d"), Path("share/app/file"), Path("src/d")});
    auto report = native_resource_report({first, second, separate});
    assert(report.collisions.size() == 1);
    const auto& collision = report.collisions.front();
    assert(collision.package == "pkg");
    assert(collision.destination == Path("share/app/file"));
    assert(collision.locations.size() == 3);
    for (const auto& location : collision.locations) {
        const auto& copy = report.components.at(location.owner)
            .at(location.delivery_index).copies.at(location.copy_index);
        assert(copy.destination.lexically_normal() == collision.destination);
    }
    assert(report.components.at({"pkg", "app"}).at(0).copies.size() == 2);
    assert(report.components.at({"pkg", "other"}).at(0).copies.size() == 1);
}

void retains_multiple_selections_for_one_owner() {
    auto debug = make_delivery("pkg", "app", "runner", "Debug");
    auto release = make_delivery("pkg", "app", "runner", "Release");
    release.state = ResourceDeliveryState::failed;
    release.diagnostic = "producer failed";
    auto report = native_resource_report({debug, release});
    const auto& selections = report.components.at({"pkg", "app"});
    assert(selections.size() == 2);
    assert(selections[0].binding.configuration == "Debug");
    assert(selections[1].binding.configuration == "Release");
    assert(selections[1].state == ResourceDeliveryState::failed);
    assert(selections[1].diagnostic == "producer failed");
    auto empty = native_resource_report({});
    assert(empty.components.empty());
    assert(empty.collisions.empty());
}

} // namespace

int main() {
    preserves_owned_deliveries();
    reports_collisions_without_dropping_copies();
    retains_multiple_selections_for_one_owner();
}
