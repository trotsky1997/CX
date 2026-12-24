#include "cx/gpui/renderer.hpp"
#include "cx/gpui/window.hpp"
#include "cx/ipc/model.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

// The IPC model adapter uses the project's reflected model support. Keep this
// payload deliberately small; the frame limit below also bounds received data.
struct Status {
    std::string service;
    std::string state;
    std::uint32_t active_jobs{};
};

int main() {
    using namespace std::chrono_literals;
    using namespace cx::ipc;
    using namespace cx::gpui;

    // This example expects a local endpoint supplied by the native IPC layer.
    // The server owns the listener and sends one bounded status frame; the
    // client owns the accepted/connected stream for the rest of the program.
    constexpr const char* endpoint_name = "cx-gpui-ipc-status";
    constexpr FrameLimits limits{4096, 4};
    std::string error;

    auto endpoint = Endpoint::local(endpoint_name);
    if (!endpoint) return 1;
    auto listener = endpoint->listen(error);
    if (!listener) return 1;
    auto connection = listener->accept_for(2s, error);
    if (!connection) return 1;

    MessageStream stream(std::move(*connection), limits);
    Status published{"build-worker", "ready", 3};
    auto outgoing = make_json_frame(published, FrameKind::notification, 1, limits);
    if (!outgoing || !stream.send_for(*outgoing, 1s)) {
        stream.close();
        return 1;
    }
    stream.close();
    listener->close();

    auto client_endpoint = Endpoint::local(endpoint_name);
    if (!client_endpoint) return 1;
    auto client_connection = client_endpoint->connect_for(2s, error);
    if (!client_connection) return 1;
    MessageStream client(std::move(*client_connection), limits);
    auto received = client.receive_for(2s);
    if (!received || !*received) {
        client.close();
        return 1;
    }
    auto status = decode_json_frame<Status>(**received, limits);
    client.close();
    if (!status) return 1;

    WindowOptions window_options;
    window_options.title = "Local IPC Status";
    window_options.width = 520;
    window_options.height = 260;
    auto window = Window::open(window_options, error);
    if (!window) return 1;
    auto renderer = Renderer::open(window->native(), error);
    if (!renderer) return 1;

    Size size{520.0F, 260.0F};
    float scale = 1.0F;
    bool dirty = true;
    std::vector<WindowEvent> events;
    while (!window->closed()) {
        if (!window->poll(events, error)) return 1;
        for (const auto& event : events) {
            if (event.kind == WindowEventKind::close) window->close();
            else if (event.kind == WindowEventKind::resize) {
                size = {static_cast<float>(event.width), static_cast<float>(event.height)};
                dirty = true;
            } else if (event.kind == WindowEventKind::dpi) {
                scale = event.scale > 0.0F ? event.scale : 1.0F;
                dirty = true;
            } else if (event.kind == WindowEventKind::redraw) dirty = true;
        }
        if (!dirty || window->closed()) continue;

        Scene scene;
        (void)scene.rect({{0, 0, size.width, size.height}, {245, 247, 250, 255}, 0});
        (void)scene.text({{24, 24}, "Local IPC status", {28, 38, 55, 255}, 24});
        (void)scene.text({{24, 78}, "Service: " + status->service, {35, 45, 60, 255}, 18});
        (void)scene.text({{24, 116}, "State: " + status->state, {35, 45, 60, 255}, 18});
        (void)scene.text({{24, 154}, "Active jobs: " + std::to_string(status->active_jobs), {35, 45, 60, 255}, 18});
        RenderOptions options;
        options.background = {245, 247, 250, 255};
        options.scale = scale;
        if (!renderer->render(scene, ImageStore{}, size, options, error)) return 1;
        dirty = false;
    }
    return 0;
}
