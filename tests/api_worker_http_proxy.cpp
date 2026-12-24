// SPDX-License-Identifier: Apache-2.0
#include <cx/api/worker_http_proxy.hpp>
#include <array>
#include <cassert>
#include <chrono>
#include <thread>

using namespace cx;
using namespace cx::api;

static net::Endpoint ephemeral() {
    return net::Endpoint::from_ipv4({std::byte{127},std::byte{},std::byte{},std::byte{1}},0);
}
static http::Response worker_response(const char* id) {
    http::Response response;
    (void)response.headers.append("X-Worker", id);
    return response;
}
static http::Response get(const net::Endpoint& endpoint) {
    std::array<char,128> address{};
    const auto formatted = endpoint.format_into(address);
    const auto text = "http://" + std::string(address.data(),formatted.written) + "/work";
    const auto view = TextView::check(text);
    assert(view);
    const auto url = http::Url::parse(*view);
    assert(url);
    http::Request request;
    http::ClientOptions options;
    options.read_timeout = options.write_timeout = std::chrono::seconds{5};
    const auto response = http::request(*url,std::move(request),options);
    assert(response);
    return *response;
}
int main() {
    auto a = net::listen(ephemeral()), b = net::listen(ephemeral()), proxy = net::listen(ephemeral());
    assert(a && b && proxy);
    const auto ae = a->local_endpoint(), be = b->local_endpoint(), front = proxy->local_endpoint();
    assert(ae && be && front);
    WorkerEndpointPool pool;
    assert(pool.publish(0,*ae) && pool.publish(1,*be));

    std::jthread first([&]{ assert(http::serve_one(*a,[](const http::Request&){return worker_response("first");})); });
    std::jthread second([&]{ assert(http::serve_one(*b,[](const http::Request&){return worker_response("second");})); });
    ServerOptions options;
    options.max_accepted = 3;
    options.max_in_flight = 1;
    std::jthread front_thread([&]{ const auto report = serve_worker_http_proxy(*proxy,pool,{},options); assert(report && report->succeeded == 3); });
    const auto one = get(*front), two = get(*front);
    assert(one.headers.first("X-Worker") == "first");
    assert(two.headers.first("X-Worker") == "second");
    assert(pool.unpublish(0) && pool.unpublish(1));
    assert(get(*front).status == 503);
}
