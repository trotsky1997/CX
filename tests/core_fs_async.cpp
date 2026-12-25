// SPDX-License-Identifier: Apache-2.0
#include <cx/async/executor.hpp>
#include <cx/fs/async.hpp>
#include <cx/fs/temporary.hpp>

#include <cassert>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <utility>

namespace {

cx::Path checked_path(const std::filesystem::path& native) {
    auto path = cx::Path::native(native);
    assert(path);
    return std::move(*path);
}

void test_async_filesystem_wrappers() {
    auto root_result = cx::Path::native(std::filesystem::temp_directory_path());
    assert(root_result);
    auto temp_result = cx::fs::TemporaryDirectory::create(*root_result, "cx-fs-async-test");
    assert(temp_result);
    auto temp = std::move(*temp_result);

    auto executor_result = cx::async::Executor::create(1, 4);
    assert(executor_result);
    auto executor = std::move(*executor_result);

    const auto write_path = checked_path(temp.path().native() / "owned-write.bin");
    const std::string payload = "async file payload\n";
    {
        auto writer_result = cx::fs::open_write(write_path, cx::fs::WriteMode::create_new);
        assert(writer_result);
        auto writer = std::move(*writer_result);
        const auto bytes = std::as_bytes(std::span(payload.data(), payload.size()));
        auto wrote = writer.write_some(cx::Bytes{bytes});
        assert(wrote && *wrote == payload.size());
        assert(writer.flush());
        assert(writer.close());
    }

    // FileRef and Path are passed by value; the wrapper's queued operation must
    // retain its own path after the caller's source objects leave scope.
    std::future<cx::Result<cx::Buffer, cx::fs::ContentError>> byte_future;
    {
        auto read_path = checked_path(write_path.native());
        auto submitted = cx::fs::read_bytes(*executor, std::move(read_path));
        assert(submitted);
        byte_future = std::move(*submitted);
    }
    auto bytes = byte_future.get();
    assert(bytes);
    assert(bytes->size() == payload.size());
    assert(std::string(reinterpret_cast<const char*>(bytes->bytes().data()), bytes->size()) == payload);

    auto text_submitted = cx::fs::read_text(*executor, cx::fs::FileRef{checked_path(write_path.native())});
    assert(text_submitted);
    auto text = text_submitted->get();
    assert(text);
    auto view = text->view();
    assert(view && view->utf8() == payload);

    const auto missing_path = checked_path(temp.path().native() / "missing.txt");
    auto missing_submitted = cx::fs::read_bytes(*executor, missing_path);
    assert(missing_submitted);
    auto missing = missing_submitted->get();
    assert(!missing);
    assert(missing.error().kind() == cx::fs::ContentErrorCode::open_failed);
    assert(missing.error().operation_id() == cx::fs::ContentOperation::open_read);

    // Occupy the sole worker behind a condition-variable gate, then queue a
    // filesystem read and request stop. Executor stop is cooperative: the
    // queued read still runs once the gate opens, so its result remains a real
    // successful read and no timing assumption is needed.
    std::mutex gate_mutex;
    std::condition_variable gate_changed;
    bool worker_entered = false;
    bool release_worker = false;
    auto blocker = executor->try_submit([&](std::stop_token) {
        std::unique_lock lock(gate_mutex);
        worker_entered = true;
        gate_changed.notify_one();
        gate_changed.wait(lock, [&] { return release_worker; });
        return 7;
    });
    assert(blocker);
    {
        std::unique_lock lock(gate_mutex);
        gate_changed.wait(lock, [&] { return worker_entered; });
    }
    auto pending = cx::fs::read_bytes(*executor, write_path);
    assert(pending);
    executor->request_stop();
    {
        std::lock_guard lock(gate_mutex);
        release_worker = true;
    }
    gate_changed.notify_one();
    assert(blocker->get() == 7);
    auto after_stop = pending->get();
    assert(after_stop);
    assert(after_stop->size() == payload.size());

    assert(executor->shutdown());
    auto closed_submission = cx::fs::read_bytes(*executor, write_path);
    assert(!closed_submission);
    assert(closed_submission.error() == cx::async::ExecutorError::closed);

    assert(std::filesystem::remove(write_path.native()));
    assert(temp.remove());
}

} // namespace

int main() {
    test_async_filesystem_wrappers();
}
