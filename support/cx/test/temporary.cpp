// SPDX-License-Identifier: Apache-2.0
#include <cx/test/temporary.hpp>

#include <exception>
#include <stdexcept>
#include <utility>

namespace cx::test {
namespace {

std::string describe_error(const fs::TemporaryError& error) {
    std::string message(error.operation());
    message += ": ";
    message += error.code();
    if (error.native_error()) {
        message += " (";
        message += error.native_error().message();
        message += ")";
    }
    return message;
}

} // namespace

TemporaryFixture::TemporaryFixture(Path parent, std::string prefix)
    : parent_(std::move(parent)), prefix_(std::move(prefix)) {}

// CoreFS owners provide best-effort cleanup if the runner never reaches
// tear_down(). Explicit cleanup below reports errors while Context is alive.
TemporaryFixture::~TemporaryFixture() = default;

void TemporaryFixture::set_up(Context& context) {
    if (directory_ || !files_.empty()) {
        context.fail("temporary fixture is already set up", SourceLocation::current(), true);
        return;
    }

    auto created = fs::TemporaryDirectory::create(parent_, prefix_);
    if (!created) {
        context.fail(describe_error(created.error()), SourceLocation::current(), true);
        return;
    }
    directory_.emplace(std::move(*created));
    // The runner calls teardown even when on_setup fails. Keep acquired
    // resources alive for that hook, then report any explicit cleanup failure.
    on_setup(context);
}

void TemporaryFixture::tear_down(Context& context) {
    if (!directory_) return; // no acquired directory, so no on_setup hook was entered
    std::exception_ptr failure;
    try {
        on_teardown(context);
    } catch (...) {
        failure = std::current_exception();
    }
    cleanup(context);
    if (failure) std::rethrow_exception(failure);
}

const Path& TemporaryFixture::directory() const & {
    if (!directory_ || !directory_->owns_directory())
        throw std::logic_error("temporary fixture directory is not available");
    return directory_->path();
}

fs::TemporaryFile& TemporaryFixture::make_file(Context& context, std::string_view prefix,
                                               std::source_location source) & {
    auto created = fs::TemporaryFile::create(directory(), prefix);
    if (!created) {
        context.fail(describe_error(created.error()), SourceLocation::current(source), true);
        throw std::runtime_error("temporary file creation failed");
    }
    auto owner = std::make_unique<fs::TemporaryFile>(std::move(*created));
    auto& file = *owner;
    files_.push_back(std::move(owner));
    return file;
}

void TemporaryFixture::cleanup(Context& context) {
    // Reverse creation order keeps all file owners alive until their explicit
    // close and removal. Continue after each reported CoreFS error.
    while (!files_.empty()) {
        auto& file = *files_.back();
        auto removed = file.close_and_remove();
        if (!removed)
            context.fail(describe_error(removed.error()), SourceLocation::current());
        files_.pop_back();
    }
    if (directory_) {
        // CoreFS remove() removes only the directory entry. A nonempty
        // directory is left in place and the failure is reported.
        auto removed = directory_->remove();
        if (!removed)
            context.fail(describe_error(removed.error()), SourceLocation::current());
        directory_.reset();
    }
}

} // namespace cx::test
