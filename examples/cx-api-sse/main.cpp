// SPDX-License-Identifier: Apache-2.0
#include <cx/api.hpp>
#include <cx/api/parameters.hpp>
#include <cx/api/sse.hpp>

#include <cstddef>
#include <cstdint>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

int main(int argc, char** argv) {
    using namespace cx::api;
    App app;
    RouteSpec events;
    events.path = "/events";
    events.operation_id = "counterEvents";
    events.summary = "Send a finite sequence of native SSE events";
    events.responses = {sse_response_spec("Counter updates"), {204, "Counter is complete", {}}};
    auto added = add_parameters(app, std::move(events),
        std::tuple{header<std::optional<std::uint64_t>>("Last-Event-ID", "Last counter event already received")},
        [](const RequestContext&, std::optional<std::uint64_t> last) {
            const auto previous = last.value_or(0);
            if (previous >= 3) {
                cx::http::Response done; done.status = 204; done.reason = "No Content"; return done;
            }
            SseOptions options;
            options.max_events = static_cast<std::size_t>(3 - previous);
            options.max_bytes = 16 * 1024;
            auto response = sse_response([next = previous + 1]() mutable -> SseEventResult {
                if (next > 3) return std::optional<cx::http::Event>{};
                cx::http::Event event;
                event.event = next == 3 ? "complete" : "counter";
                event.id = std::to_string(next);
                event.data = "Counter " + std::to_string(next);
                event.retry = 1000;
                ++next;
                return std::optional<cx::http::Event>(std::move(event));
            }, options);
            if (response) return std::move(*response);
            cx::http::Response failure; failure.status = 500; failure.reason = "Internal Server Error"; return failure;
        });
    if (!added) { std::cerr << added.error().detail << '\n'; return 2; }
    RouteSpec page; page.path = "/"; page.operation_id = "eventPage";
    page.responses.push_back({200, "Finite SSE example", BodySpec{"text/html", cx::json::object{{"type", "string"}}, true}});
    if (!app.add(std::move(page), [](const RequestContext&) {
        cx::http::Response response;
        (void)response.headers.set("Content-Type", "text/html; charset=utf-8");
        constexpr std::string_view html = R"HTML(<!doctype html>
<meta charset="utf-8">
<title>CX native server-sent events</title>
<h1>Finite counter stream</h1>
<pre id="events"></pre>
<script>
const output = document.getElementById("events");
const source = new EventSource("/events");
source.addEventListener("counter", event => {
    output.textContent += event.lastEventId + ": " + event.data + "\n";
});
source.addEventListener("complete", event => {
    output.textContent += event.lastEventId + ": " + event.data + "\nComplete.\n";
    source.close();
});
source.onerror = () => { output.textContent += "Connection ended or reconnecting.\n"; };
</script>)HTML";
        for (const unsigned char ch : html) response.body.push_back(static_cast<std::byte>(ch));
        return response;
    })) return 2;
    const OpenApiInfo info{"CX native SSE", "1.0", "Owned finite event producer over the ordinary HTTP server"};
    if (!expose_openapi(app, info) || !mount_docs(app, info, true)) return 2;
    std::vector<std::string_view> arguments;
    for (int i = 1; i < argc; ++i) arguments.emplace_back(argv[i]);
    const auto request = parse_runner_arguments(arguments);
    if (!request) { std::cerr << request.error().detail << '\n'; return 2; }
    auto result = run(app, *request, {}, {}, info);
    if (!result) { std::cerr << result.error().detail << '\n'; return 1; }
    if (request->emit_openapi) std::cout << *result << '\n';
    return 0;
}
