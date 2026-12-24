// SPDX-License-Identifier: Apache-2.0
#include <cx/ipc/file_lock.hpp>
#include <cassert>
#include <chrono>
#include <filesystem>
#include <string>
#include <thread>

int main() {
    using namespace std::chrono_literals;
    const auto path = std::filesystem::temp_directory_path() /
        ("cx-ipc-file-lock-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    cx::ipc::FileLock first;
    auto acquired = cx::ipc::FileLock::acquire(first, path, cx::ipc::FileLockMode::exclusive, 100ms);
    assert(acquired && *acquired && first.owns_lock());

    cx::ipc::FileLock contender;
    auto timed_out = cx::ipc::FileLock::acquire(contender, path, cx::ipc::FileLockMode::exclusive, 30ms);
    assert(timed_out && !*timed_out && !contender.owns_lock());

    first.close();
    auto shared = cx::ipc::FileLock::acquire(contender, path, cx::ipc::FileLockMode::shared, 100ms);
    assert(shared && *shared && contender.owns_lock());
    cx::ipc::FileLock moved(std::move(contender));
    assert(moved.owns_lock() && !contender.owns_lock());
    moved.close();
    std::filesystem::remove(path);
}
