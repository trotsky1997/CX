#pragma once

#include "async_view_updates.hpp"
#include "file_dialog.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <stop_token>
#include <vector>

namespace cx::gpui {

// Owns the lifecycle of one explicitly requested file dialog. All flow methods,
// including destruction and moves, must run on the UI owner thread.
class FileDialogFlow final {
public:
    using RequestId = std::uint64_t;
    enum class State { idle, pending, completed, cancelled, failed, stale };
    enum class Kind { open, save };

    struct Snapshot {
        RequestId request_id{};
        std::uint64_t context_version{};
        State state{State::idle};
    };

    using Provider = std::function<FileDialogResult(
        Kind, NativeWindow, const std::vector<FileDialogFilter>&)>;
    using Completion = std::function<void(FileDialogResult)>;
    // The provider owns the filters and completion passed to it. It may retain
    // them and invoke completion from a caller-owned worker. Stop is cooperative.
    using AsyncProvider = std::function<void(
        Kind, NativeWindow, std::vector<FileDialogFilter>, std::stop_token, Completion)>;
    // Must be thread-safe and accept calls from any provider thread. It must
    // arrange for each job to run on the UI owner thread. It may run a job
    // inline only when already on that thread. It must remain safe to call
    // while outstanding completions exist, including after flow destruction,
    // and must not throw. Queued jobs may be discarded during UI shutdown.
    using Dispatch = std::function<void(std::function<void()>)>;
    using Apply = std::function<void(RequestId, const std::filesystem::path&)>;

    explicit FileDialogFlow(Provider provider);
    explicit FileDialogFlow(AsyncProvider provider);
    ~FileDialogFlow();
    FileDialogFlow(const FileDialogFlow&) = delete;
    FileDialogFlow& operator=(const FileDialogFlow&) = delete;
    FileDialogFlow(FileDialogFlow&&) noexcept;
    FileDialogFlow& operator=(FileDialogFlow&&) noexcept;

    // A changed document version or window invalidates the active request.
    void set_context(std::uint64_t document_version, NativeWindow window);
    void cancel() noexcept;

    // Invoke only in response to an explicit user action. Selected paths are
    // owned by the flow during apply. Apply runs on the UI owner thread.
    [[nodiscard]] RequestId request_open(
        const std::vector<FileDialogFilter>& filters, Dispatch dispatch, Apply apply);
    [[nodiscard]] RequestId request_save(
        const std::vector<FileDialogFilter>& filters, Dispatch dispatch, Apply apply);

    [[nodiscard]] Snapshot snapshot() const noexcept;

private:
    struct Shared;
    [[nodiscard]] RequestId request(Kind, const std::vector<FileDialogFilter>&,
                                    Dispatch, Apply);
    std::shared_ptr<Shared> shared_;
};

} // namespace cx::gpui
