// SPDX-License-Identifier: Apache-2.0
#include <cx/ipc/service_lifecycle_context.hpp>

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <exception>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

namespace cx::ipc {

struct ServiceLeasePool::State {
    explicit State(std::size_t limit) : capacity(limit) {}
    const std::size_t capacity;
    std::size_t active = 0;
    bool closed = false;
    mutable std::mutex mutex;
    std::condition_variable idle;
};

ServiceLeasePool::Lease::Lease(std::shared_ptr<State> state) noexcept
    : state_(std::move(state)) {}
ServiceLeasePool::Lease::~Lease() { release(); }
ServiceLeasePool::Lease::Lease(Lease&& other) noexcept
    : state_(std::move(other.state_)) {}
ServiceLeasePool::Lease& ServiceLeasePool::Lease::operator=(Lease&& other) noexcept {
    if (this != &other) {
        release();
        state_ = std::move(other.state_);
    }
    return *this;
}
void ServiceLeasePool::Lease::release() noexcept {
    auto state = std::move(state_);
    if (!state) return;
    {
        std::lock_guard lock(state->mutex);
        --state->active;
    }
    state->idle.notify_all();
}
ServiceLeasePool::Lease::operator bool() const noexcept {
    return static_cast<bool>(state_);
}
ServiceLeasePool::ServiceLeasePool(std::size_t capacity)
    : state_(std::make_shared<State>(capacity)) {
    if (capacity == 0) throw std::invalid_argument("lease capacity must be positive");
}
ServiceLeasePool::~ServiceLeasePool() { close(); }
std::optional<ServiceLeasePool::Lease> ServiceLeasePool::try_acquire() {
    std::lock_guard lock(state_->mutex);
    if (state_->closed || state_->active == state_->capacity) return std::nullopt;
    ++state_->active;
    return Lease(state_);
}
void ServiceLeasePool::close() noexcept {
    std::lock_guard lock(state_->mutex);
    state_->closed = true;
}
std::size_t ServiceLeasePool::in_flight() const {
    std::lock_guard lock(state_->mutex);
    return state_->active;
}
bool ServiceLeasePool::wait_until_idle(ServiceClock::time_point deadline) const {
    std::unique_lock lock(state_->mutex);
    return state_->idle.wait_until(lock, deadline, [&] { return state_->active == 0; });
}

struct ServiceLifecycleContext::Impl {
    std::stop_source stop;
    LocalServiceReport report;
    std::thread service;

    Impl(Listener owned, ConnectionHandler callback, LocalServiceOptions settings) {
        if (!owned.open() || !callback || !settings.max_in_flight || !settings.max_accepted)
            throw std::invalid_argument("an open listener, handler and positive limits are required");
        auto executor = cx::async::Executor::create(
            std::min(settings.max_in_flight, settings.max_accepted), settings.max_in_flight);
        if (!executor) throw std::runtime_error("failed to start IPC service executor");
        service = std::thread([this, listener = std::move(owned), handler = std::move(callback),
                               options = settings, executor = std::move(*executor)]() mutable {
            try {
                auto result = serve_local(std::move(listener), *executor, std::move(handler),
                                          options, stop.get_token());
                if (result) report = std::move(*result);
                else {
                    report.exit = ServiceExit::failure;
                    report.errors.push_back(std::move(result.error()));
                }
            } catch (const std::exception& error) {
                report.exit = ServiceExit::failure;
                report.errors.push_back({ErrorCode::system, "service", error.what()});
            } catch (...) {
                report.exit = ServiceExit::failure;
                report.errors.push_back({ErrorCode::system, "service", "unknown exception"});
            }
        });
    }
};

ServiceLifecycleContext::ServiceLifecycleContext(
    Listener listener, ConnectionHandler handler, LocalServiceOptions options)
    : impl_(std::make_unique<Impl>(std::move(listener), std::move(handler), options)) {}
ServiceLifecycleContext::~ServiceLifecycleContext() {
    request_stop();
    if (impl_->service.joinable()) impl_->service.join();
}
void ServiceLifecycleContext::request_stop() noexcept { impl_->stop.request_stop(); }
std::stop_token ServiceLifecycleContext::stop_token() const noexcept {
    return impl_->stop.get_token();
}
LocalServiceReport ServiceLifecycleContext::wait() {
    if (impl_->service.joinable()) impl_->service.join();
    return impl_->report;
}

} // namespace cx::ipc
