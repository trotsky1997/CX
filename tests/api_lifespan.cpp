// SPDX-License-Identifier: Apache-2.0
#include <cx/api/runner.hpp>
#include <cassert>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <vector>

using namespace cx::api;

namespace {

RunnerRequest loopback_request() {
    RunnerRequest request;
    request.options.endpoint=*runner_endpoint("127.0.0.1","0");
    return request;
}

void service_order() {
    App app;
    std::vector<int> order;
    assert(app.lifespan().add([&] {
        order.push_back(1);
        return [&] { order.push_back(6); };
    }));
    assert(app.lifespan().add([&] {
        order.push_back(2);
        return [&] { order.push_back(5); };
    }));
    assert(!app.lifespan().add({}));

    std::stop_source stop;
    RunnerCallbacks callbacks;
    callbacks.startup=[&](const cx::net::Endpoint& bound) {
        assert(bound.port()!=0);
        order.push_back(3);
        stop.request_stop();
    };
    callbacks.shutdown=[&](const ServerReport& report) {
        assert(report.stopped);
        order.push_back(4);
    };
    auto result=run(app,loopback_request(),stop.get_token(),std::move(callbacks));
    assert(result);
    assert((order==std::vector<int>{1,2,3,4,5,6}));

    auto document=loopback_request();
    document.emit_openapi=true;
    assert(run(app,document));
    assert(order.size()==6);
}

void startup_failure() {
    App app;
    std::vector<int> order;
    assert(app.lifespan().add([&] {
        order.push_back(1);
        return [&] { order.push_back(4); };
    }));
    assert(app.lifespan().add([&] {
        order.push_back(2);
        return [&] {
            order.push_back(3);
            throw std::runtime_error("cleanup fault");
        };
    }));
    assert(app.lifespan().add([]()->LifespanCleanup {
        throw std::runtime_error("startup fault");
    }));
    assert(app.lifespan().add([&] {
        order.push_back(99);
        return LifespanCleanup{};
    }));
    bool started=false;
    RunnerCallbacks callbacks;
    callbacks.startup=[&](const cx::net::Endpoint&) { started=true; };
    auto result=run(app,loopback_request(),{},std::move(callbacks));
    assert(!result && !started && result.error().code==RunnerErrorCode::lifespan);
    assert(result.error().detail.find("startup fault")!=std::string::npos);
    assert(result.error().detail.find("cleanup fault")!=std::string::npos);
    assert((order==std::vector<int>{1,2,3,4}));
}

void cleanup_on_runner_failure() {
    App app;
    int cleaned=0;
    assert(app.lifespan().add([&] { return [&] { ++cleaned; }; }));
    RunnerCallbacks callbacks;
    callbacks.startup=[](const cx::net::Endpoint&) { throw std::runtime_error("callback fault"); };
    auto failed=run(app,loopback_request(),{},std::move(callbacks));
    assert(!failed && failed.error().code==RunnerErrorCode::callback && cleaned==1);

    auto invalid=loopback_request();
    invalid.options.workers=1025;
    auto server_failure=run(app,invalid);
    assert(!server_failure && server_failure.error().code==RunnerErrorCode::serve && cleaned==2);
}

void cleanup_failure_does_not_skip_other_actions() {
    App app;
    int cleaned=0;
    assert(app.lifespan().add([&] { return [&] { ++cleaned; }; }));
    assert(app.lifespan().add([] {
        return [] { throw std::runtime_error("shutdown fault"); };
    }));
    std::stop_source already_stopped;
    already_stopped.request_stop();
    auto result=run(app,loopback_request(),already_stopped.get_token());
    assert(!result && result.error().code==RunnerErrorCode::lifespan && cleaned==1);
    assert(result.error().detail.find("shutdown fault")!=std::string::npos);

    auto started=app.lifespan().start();
    assert(started);
    LifespanSession session(std::move(*started));
    assert(session.close());
    assert(!session.close() && cleaned==2);
}

} // namespace

int main() {
    service_order();
    startup_failure();
    cleanup_on_runner_failure();
    cleanup_failure_does_not_skip_other_actions();
}
