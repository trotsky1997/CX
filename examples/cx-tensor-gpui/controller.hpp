// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "application.hpp"
#include <cx/gpui/async_view_updates.hpp>
#include <cx/gpui/ipc_notifications.hpp>
#include <atomic>
#include <thread>

namespace cx_tensor_gpui_example {
// All mutable View/State work is confined to the Dispatcher owner. Workers
// own their input and return owning records; stop() joins them before teardown.
class Controller {
    ui::View<Workbench>& view_;
    ui::AsyncViewUpdater<Workbench> updates_;
    ui::State<ui::NotificationPayload> notifications_{{}};
    ui::IpcNotifications bridge_;
    ui::Subscription subscription_;
    std::optional<cx::ipc::Endpoint> endpoint_;
    std::jthread compute_,receiver_;
    std::atomic<std::uint64_t> compute_queue_failed_{0};
    std::atomic<bool> ipc_queue_failed_{false};
    bool stopped_{};
public:
    Controller(ui::Dispatcher& dispatcher,ui::View<Workbench>& view,
               std::optional<cx::ipc::Endpoint> endpoint={})
        :view_(view),updates_(dispatcher,view),bridge_(dispatcher,notifications_,65536),
         endpoint_(std::move(endpoint)) {
        subscription_=notifications_.subscribe([this](const auto& payload) {
            const std::string bytes(reinterpret_cast<const char*>(payload.data()),payload.size());
            view_.update([&](Workbench& app,ui::Context<Workbench>& context) { app.accept(bytes); context.notify(); });
        });
        view_.update([this](Workbench& app,ui::Context<Workbench>& context) {
            app.ipc_enabled=endpoint_.has_value();
            if(endpoint_) app.ipc_status="Selected local endpoint: "+endpoint_->address+"; Receive reads one notification";
            app.start=[this](std::string input,std::uint64_t generation,std::uint64_t id,ActivationOp operation) {
                compute_=std::jthread([this,input=std::move(input),generation,id,operation](std::stop_token stop) {
                    std::expected<ActivationSnapshot,std::string> result=std::unexpected("Computation failed");
                    try { result=compute_activation(input,operation,stop); }
                    catch(const std::exception& error) { result=std::unexpected(error.what()); }
                    if(stop.stop_requested()) return;
                    auto ticket=updates_.dispatch([result=std::move(result),generation,id](Workbench& app,ui::Context<Workbench>& context) mutable {
                        (void)app.complete(id,generation,std::move(result)); context.notify();
                    },stop);
                    if(ticket.is_done() && ticket.status()==ui::UpdateStatus::QueueRejected)
                        compute_queue_failed_.store(id,std::memory_order_release);
                });
            };
            app.cancel=[this] { compute_.request_stop(); };
            app.receive=[this] {
                receiver_=std::jthread([this](std::stop_token stop) {
                    std::string error;
                    bool queued=false;
                    try {
                        cx::ipc::ConnectOptions options; options.timeout=std::chrono::seconds(2);
                        auto connection=cx::ipc::Connection::connect(*endpoint_,options);
                        if(!connection) error=connection.error().message;
                        else if(!stop.stop_requested()) {
                            cx::ipc::MessageStream stream(std::move(*connection),cx::ipc::FrameLimits{65536,8});
                            const auto status=bridge_.receive_one(stream,std::chrono::seconds(2),stop);
                            queued=status==ui::NotificationResult::queued;
                            if(!queued) {
                                switch(status) {
                                case ui::NotificationResult::disconnected: error="Local peer closed without a notification"; break;
                                case ui::NotificationResult::ignored: error="Received a frame outside the notification channel"; break;
                                case ui::NotificationResult::too_large: error="Notification exceeds 64 KiB"; break;
                                case ui::NotificationResult::dispatcher_rejected: error="UI queue is full"; break;
                                case ui::NotificationResult::stopped: error="Receive cancelled"; break;
                                default: error="Receive timed out or the local stream failed"; break;
                                }
                            }
                        }
                    } catch(const std::exception& failure) { error=failure.what(); }
                    if(stop.stop_requested()) return;
                    auto ticket=updates_.dispatch([error=std::move(error),queued](Workbench& app,ui::Context<Workbench>& context) {
                        app.ipc_busy=false;
                        if(!queued) { app.ipc_status=error; app.record("ipc.receive.failed"); }
                        context.notify();
                    },stop);
                    if(ticket.is_done() && ticket.status()==ui::UpdateStatus::QueueRejected)
                        ipc_queue_failed_.store(true,std::memory_order_release);
                });
            };
            context.notify();
        });
    }
    ~Controller() { stop(); }
    Controller(const Controller&)=delete;
    Controller& operator=(const Controller&)=delete;
    // Pumped on the normal UI owner thread, including the queue-rejection path.
    void poll() {
        const auto computation=compute_queue_failed_.exchange(0,std::memory_order_acq_rel);
        const auto notification=ipc_queue_failed_.exchange(false,std::memory_order_acq_rel);
        if(computation || notification) view_.update([=](Workbench& app,ui::Context<Workbench>& context) {
            if(computation && computation==app.job_id) { app.busy=false; app.status="UI queue rejected the computed result; try again"; }
            if(notification) { app.ipc_busy=false; app.ipc_status="UI queue rejected the receive result; try again"; }
            context.notify();
        });
    }
    void stop() {
        if(stopped_) return;
        stopped_=true; bridge_.stop(); compute_.request_stop(); receiver_.request_stop();
        if(compute_.joinable()) compute_.join();
        if(receiver_.joinable()) receiver_.join();
        subscription_.reset();
        view_.update([](Workbench& app,ui::Context<Workbench>& context) {
            ++app.job_id; app.busy=false; app.ipc_busy=false; app.start={}; app.cancel={}; app.receive={}; context.notify();
        });
    }
};
} // namespace cx_tensor_gpui_example
