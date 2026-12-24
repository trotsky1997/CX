// SPDX-License-Identifier: Apache-2.0
#include "../src/cps_lock.hpp"
#include <cassert>

using namespace cx::cps;

int main() {
    Package package;
    package.descriptor = Path("/logical/p.cps");
    package.name = "sample";
    package.version = "1.2.0";
    package.version_schema = "simple";
    package.configurations = {"Release"};
    package.platform = Json{{"os", "test"}};
    package.components = Json{{"core", Json::object()}};

    Resolution resolution;
    resolution.selected = Json::array({Json{{"package", "sample"},
        {"component", "core"}, {"configuration", "Release"}}});
    resolution.usage.includes = {"include/a", "include/b"};
    auto made = make_lock_records({package}, resolution);
    assert(made && made->size() == 1);
    const auto& record = made->front();
    assert(record.descriptor == "/logical/p.cps");
    assert(record.usage.includes.size() == 2);
    assert(record.usage.includes[0] == "include/a");

    Json encoded = lock_record_json(record);
    auto decoded = lock_record_from_json(encoded);
    assert(decoded);
    auto restored = restore_lock_record(*decoded, {package});
    assert(restored && *restored == 0);

    Package other = package;
    other.version = "1.2.1";
    auto mismatch = restore_lock_record(record, {other});
    assert(!mismatch && mismatch.error().code == LockErrorCode::version_mismatch);

    other = package;
    other.platform = Json{{"os", "other"}};
    mismatch = restore_lock_record(record, {other});
    assert(!mismatch && mismatch.error().code == LockErrorCode::platform_mismatch);
    return 0;
}
