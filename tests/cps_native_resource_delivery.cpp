// SPDX-License-Identifier: Apache-2.0
#include "../src/cps_native_resource_delivery.hpp"

#include <cassert>
#include <stdexcept>

namespace {
using namespace cx;
using namespace cx::cps;

// Absolute lexical paths appropriate to the host platform. No files are created.
Path fixture_root() {
#ifdef _WIN32
    return Path("C:/fixture");
#else
    return Path("/fixture");
#endif
}

PackageResourceBinding fixture_binding() {
    return {"Demo", "viewer", "viewer-node", "target-id", "dev", "Debug",
            fixture_root() / "build/resources", Path("share/Demo/viewer")};
}

Json fixture_report() {
    const auto root = fixture_root();
    Json stage = {{"application", "viewer-node"}, {"status", "staged"},
        {"files", Json::array({
            Json{{"source", u8(root / "src/config.json")},
                 {"destination", u8(root / "build/resources/config.json")}},
            Json{{"source", u8(root / "src/icon.png")},
                 {"destination", u8(root / "build/resources/images/icon.png")}}
        })}};
    Json app = {{"node", "viewer-node"}, {"component", "viewer"}, {"package", "Demo"},
        {"kind", "app"}, {"role", "target"}, {"target", "target-id"},
        {"configuration", "dev"}, {"resourceStaging", stage}};
    Json host = app;
    host["role"] = "host";
    host["node"] = "host-tool";
    return Json{{"artifacts", Json::array({host, app})},
        {"resourceStaging", {{"applications", Json::array({stage})}}}};
}

template<class F> void rejects(F action) {
    bool rejected = false;
    try { action(); } catch (const std::invalid_argument&) { rejected = true; }
    assert(rejected);
}

// Entry point for the project's normal test runner.
} // namespace

void test_cps_native_resource_delivery() {
    using namespace cx;
    using namespace cx::cps;
    auto binding = fixture_binding();
    auto report = fixture_report();
    auto deliveries = native_resource_deliveries({binding}, report);
    assert(deliveries.size() == 1);
    assert(deliveries[0].state == ResourceDeliveryState::complete);
    assert(deliveries[0].copies.size() == 2);
    assert(deliveries[0].copies[0].destination == Path("share/Demo/viewer/config.json"));
    assert(deliveries[0].copies[0].source == fixture_root() / "build/resources/config.json");
    assert(deliveries[0].copies[0].original_source == fixture_root() / "src/config.json");
    InstallManifestOptions options;
    options.package = "Demo";
    append_native_resource_artifacts(options, deliveries);
    assert(options.artifacts.size() == 2);
    assert(options.artifacts[0].component == "viewer");
    assert(options.artifacts[0].kind == "resource");
    rejects([&] { append_native_resource_artifacts(options, deliveries); });
    assert(options.artifacts.size() == 2);

    auto missing = report;
    missing["artifacts"].erase(missing["artifacts"].begin() + 1);
    auto unavailable = native_resource_deliveries({binding}, missing);
    assert(unavailable[0].state == ResourceDeliveryState::unavailable);
    rejects([&] { append_native_resource_artifacts(options, unavailable); });

    auto failed = report;
    failed["artifacts"][1]["resourceStaging"]["status"] = "failed";
    auto failure = native_resource_deliveries({binding}, failed);
    assert(failure[0].state == ResourceDeliveryState::failed);
    assert(failure[0].copies.empty());
    rejects([&] { append_native_resource_artifacts(options, failure); });

    auto fallback = report;
    fallback["artifacts"][1].erase("resourceStaging");
    assert(native_resource_deliveries({binding}, fallback)[0].copies.size() == 2);
    auto pending = report;
    pending["artifacts"][1]["resourceStaging"]["status"] = "awaiting-linked-output";
    assert(native_resource_deliveries({binding}, pending)[0].state == ResourceDeliveryState::unavailable);

    auto escape = report;
    escape["artifacts"][1]["resourceStaging"]["files"][0]["destination"] =
        u8(fixture_root() / "build/other.json");
    rejects([&] { native_resource_deliveries({binding}, escape); });
    // Directory roots may be written with trailing separators or dot components.
    auto directory_root = binding;
    directory_root.staged_root /= "";
    assert(native_resource_deliveries({directory_root}, report)[0].copies.size() == 2);
    directory_root.staged_root = binding.staged_root / ".";
    assert(native_resource_deliveries({directory_root}, report)[0].copies[0].destination ==
           Path("share/Demo/viewer/config.json"));
    directory_root.staged_root = fixture_root().root_path();
    assert(native_resource_deliveries({directory_root}, report)[0].copies.size() == 2);
    auto directory_mapping = report;
    directory_mapping["artifacts"][1]["resourceStaging"]["files"][0]["destination"] =
        u8(binding.staged_root / "nested" / "");
    rejects([&] { native_resource_deliveries({binding}, directory_mapping); });
    directory_mapping["artifacts"][1]["resourceStaging"]["files"][0]["destination"] =
        u8(binding.staged_root);
    rejects([&] { native_resource_deliveries({binding}, directory_mapping); });

    auto duplicate = report;
    auto file = duplicate["artifacts"][1]["resourceStaging"]["files"][0];
    duplicate["artifacts"][1]["resourceStaging"]["files"].push_back(file);
    rejects([&] { native_resource_deliveries({binding}, duplicate); });
    auto invalid_binding = binding;
    invalid_binding.destination = "../outside";
    rejects([&] { native_resource_deliveries({invalid_binding}, report); });
    auto other_config = binding;
    other_config.source_configuration = "release";
    other_config.configuration = "Release";
    assert(native_resource_deliveries({other_config}, report)[0].state == ResourceDeliveryState::unavailable);
}

int main() { test_cps_native_resource_delivery(); }
