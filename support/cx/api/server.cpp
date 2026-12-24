// SPDX-License-Identifier: Apache-2.0
#include "server.hpp"

#include <deque>
#include <mutex>
#include <thread>

namespace cx::api {
cx::Result<ServerReport, ServerError> serve(net::Listener& listener,
       const http::Handler& handler, std::stop_token stop, ServerOptions options) {
    if(options.max_in_flight==0 || options.max_in_flight>1024 || !handler ||
       options.accept_poll_interval.count()<=0 ||
       options.connection.read_timeout.count()<=0 || options.connection.write_timeout.count()<=0)
        return std::unexpected(ServerError{ServerErrorCode::invalid_options,{}});

    if(stop.stop_possible()) options.connection.cancellation=stop;
    ServerReport report;
    std::mutex result_mutex;
    std::deque<std::jthread> active;
    auto join_oldest=[&] {
        if(active.empty()) return;
        active.front().join();
        active.pop_front();
    };
    auto drain=[&] { while(!active.empty()) join_oldest(); };

    while(report.accepted<options.max_accepted && !stop.stop_requested()) {
        if(active.size()>=options.max_in_flight) join_oldest();
        if(stop.stop_requested()) break;
        const auto deadline=std::chrono::steady_clock::now()+options.accept_poll_interval;
        auto accepted=listener.accept_until(deadline,stop);
        if(!accepted) {
            if(stop.stop_requested() || accepted.error().code=="cancelled") break;
            if(accepted.error().code=="timeout") continue;
            auto error=std::move(accepted.error());
            drain();
            return std::unexpected(ServerError{ServerErrorCode::accept,std::move(error)});
        }
        ++report.accepted;
        try {
            active.emplace_back([stream=std::move(*accepted),&handler,connection=options.connection,service=options.connection_service,
                                 &report,&result_mutex]() mutable {
                bool ok=false;
                try {
                    if(service) ok=static_cast<bool>(service(std::move(stream),handler,connection));
                    else ok=static_cast<bool>(http::serve_connection(std::move(stream),handler,connection));
                }
                catch(...) {}
                std::lock_guard lock(result_mutex);
                if(ok) ++report.succeeded; else ++report.errors;
            });
        } catch(...) {
            drain();
            return std::unexpected(ServerError{ServerErrorCode::worker_start,{}});
        }
    }
    report.stopped=stop.stop_requested();
    drain();
    return report;
}
}
