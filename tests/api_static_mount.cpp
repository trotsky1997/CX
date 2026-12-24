// SPDX-License-Identifier: Apache-2.0
#include <cx/api/static_mount.hpp>

#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

namespace {

void write_file(const std::filesystem::path& path, std::string_view contents) {
    std::ofstream out(path, std::ios::binary);
    assert(out);
    out.write(contents.data(), static_cast<std::streamsize>(contents.size()));
    assert(out.good());
}

cx::http::Request request(std::string method, std::string target) {
    cx::http::Request req;
    req.method = std::move(method);
    req.target = std::move(target);
    return req;
}

} // namespace

int main() {
    const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto root = std::filesystem::temp_directory_path() /
        ("cx-static-mount-" + std::to_string(nonce));
    std::filesystem::create_directories(root / "assets");
    write_file(root / "assets" / "hello.txt", "hello static");
    write_file(root / "index.html", "home");

    cx::api::App app;
    cx::api::StaticMountOptions options;
    options.url_prefix = "/static";
    options.root = root;
    options.index_fallback = true;
    auto mounted = cx::api::add_static_mount(app, options);
    assert(mounted);

    auto get = app.dispatch(request("GET", "/static/assets/hello.txt"));
    assert(get.status == 200);
    assert(std::string(reinterpret_cast<const char*>(get.body.data()), get.body.size()) == "hello static");
    assert(get.headers.first("Content-Type").value_or("") == "text/plain; charset=utf-8");

    auto head = app.dispatch(request("HEAD", "/static/assets/hello.txt"));
    assert(head.status == 200);
    assert(head.body.empty());

    auto traversal = app.dispatch(request("GET", "/static/%2e%2e/outside.txt"));
    assert(traversal.status == 400 || traversal.status == 404);

    auto index = app.dispatch(request("GET", "/static/index.html"));
    assert(index.status == 200);

    std::error_code ignored;
    std::filesystem::remove_all(root, ignored);
    return 0;
}
