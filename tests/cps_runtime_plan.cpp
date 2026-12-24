// SPDX-License-Identifier: Apache-2.0
#include "../src/cps_runtime_plan.hpp"

#include <cassert>

using namespace cx::cps;

int main() {
    RuntimePlanOptions options;
    options.destination_directory = "stage/runtime";
    options.configuration = "Release";
    options.target = Json{{"os", "linux"}};

    Usage usage;
    usage.runtime_files = {"/opt/one/libalpha.so", "/opt/two/data.bin", "/opt/one/libalpha.so"};
    auto result = runtime_plan(usage, options);
    assert(result);
    assert(result->configuration == "Release");
    assert(result->target == options.target);
    assert(result->files.size() == 2);
    assert(result->files[0].source == Path("/opt/one/libalpha.so"));
    assert(result->files[0].destination == Path("stage/runtime/libalpha.so"));
    assert(result->search_directories.size() == 2);

    Usage collision;
    collision.runtime_files = {"/opt/one/libsame.so", "/opt/two/libsame.so"};
    auto conflict = runtime_plan(collision, options);
    assert(!conflict);
    assert(conflict.error().code == "cps-runtime-destination-conflict");

    RuntimePlanOptions windows = options;
    windows.windows = true;
    windows.destination_directory = "stage\\runtime";
    Usage windows_usage;
    windows_usage.runtime_files = {"C:\\Program Files\\One\\THING.dll", "D:\\Other\\thing.DLL"};
    auto windows_conflict = runtime_plan(windows_usage, windows);
    assert(!windows_conflict);
    assert(windows_conflict.error().code == "cps-runtime-destination-conflict");

    Usage windows_distinct;
    windows_distinct.runtime_files = {"C:\\Program Files\\One\\THING.dll"};
    auto windows_result = runtime_plan(windows_distinct, windows);
    assert(windows_result);
    assert(windows_result->files[0].destination == Path("stage\\runtime/THING.dll"));
    return 0;
}
