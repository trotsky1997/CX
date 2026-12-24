// SPDX-License-Identifier: Apache-2.0
#include <cx/api/tls_server.hpp>
#include <cx/net/tcp.hpp>

#include <openssl/ssl.h>
#include <openssl/bio.h>

#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <thread>

namespace {
template<class T>
void require(const T& condition, const char* message) {
    if (!static_cast<bool>(condition)) {
        std::fprintf(stderr, "API TLS service test failed: %s\n", message);
        std::abort();
    }
}

struct ContextDeleter {
    void operator()(SSL_CTX* context) const noexcept { SSL_CTX_free(context); }
};
struct BioDeleter {
    void operator()(BIO* bio) const noexcept { BIO_free_all(bio); }
};

void request_hello(SSL_CTX* context, const std::string& address) {
    std::unique_ptr<BIO, BioDeleter> client(BIO_new_ssl_connect(context));
    require(client, "create client BIO");
    SSL* ssl = nullptr;
    BIO_get_ssl(client.get(), &ssl);
    require(ssl, "get client SSL");
    require(SSL_set1_host(ssl, "localhost") == 1, "set verified hostname");
    require(SSL_set_tlsext_host_name(ssl, "localhost") == 1, "set TLS server name");
    require(BIO_set_conn_hostname(client.get(), address.c_str()) == 1, "set loopback address");
    require(BIO_do_connect(client.get()) == 1, "connect to loopback");
    require(BIO_do_handshake(client.get()) == 1, "complete TLS handshake");
    require(SSL_get_verify_result(ssl) == X509_V_OK, "verify server certificate");

    constexpr std::string_view request =
        "GET /hello HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n";
    std::size_t sent = 0;
    while (sent < request.size()) {
        const int count = SSL_write(ssl, request.data() + sent,
                                    static_cast<int>(request.size() - sent));
        require(count > 0, "write request");
        sent += static_cast<std::size_t>(count);
    }

    constexpr std::string_view expected_body = "hello over TLS";
    std::string response;
    std::array<char, 1024> buffer{};
    std::size_t body_start = std::string::npos;
    while (body_start == std::string::npos || response.size() - body_start < expected_body.size()) {
        const int count = SSL_read(ssl, buffer.data(), static_cast<int>(buffer.size()));
        require(count > 0, "read response");
        response.append(buffer.data(), static_cast<std::size_t>(count));
        require(response.size() <= 65536, "response size limit");
        if (body_start == std::string::npos) {
            const auto separator = response.find("\r\n\r\n");
            if (separator != std::string::npos) body_start = separator + 4;
        }
    }
    require(response.starts_with("HTTP/1.1 200 "), "HTTP status 200");
    require(std::string_view(response).substr(body_start) == expected_body, "response body");
}
}

int main(int argc, char** argv) {
    using namespace std::chrono_literals;
    if (argc != 3) {
        std::fprintf(stderr, "Usage: %s CERT KEY\n", argv[0]);
        return 2;
    }

    cx::http::TlsServerOptions tls_options;
    tls_options.certificate_chain = std::filesystem::path(argv[1]);
    tls_options.private_key = std::filesystem::path(argv[2]);
    tls_options.handshake_timeout = 5s;
    auto context = cx::http::TlsServerContext::create(tls_options);
    require(context, "create TLS server context");

    auto listener = cx::net::listen(cx::net::Endpoint::from_ipv4(
        {std::byte{127}, std::byte{0}, std::byte{0}, std::byte{1}}, 0));
    require(listener, "listen on loopback");
    auto endpoint = listener->local_endpoint();
    require(endpoint, "get local endpoint");
    require(endpoint->port() != 0, "get assigned port");
    const auto address = std::string("127.0.0.1:") + std::to_string(endpoint->port());

    std::unique_ptr<SSL_CTX, ContextDeleter> client_context(SSL_CTX_new(TLS_client_method()));
    require(client_context, "create client TLS context");
    SSL_CTX_set_verify(client_context.get(), SSL_VERIFY_PEER, nullptr);
    require(SSL_CTX_load_verify_locations(client_context.get(), argv[1], nullptr) == 1,
            "load test certificate trust");

    std::atomic<unsigned> calls{0};
    const cx::http::Handler handler = [&](const cx::http::Request& request) {
        require(request.method == "GET" && request.target == "/hello" &&
                request.version == "HTTP/1.1", "received HTTP/1.1 GET");
        calls.fetch_add(1, std::memory_order_relaxed);
        cx::http::Response response;
        constexpr std::string_view body = "hello over TLS";
        for (char c : body) response.body.push_back(static_cast<std::byte>(c));
        require(response.headers.set("Content-Type", "text/plain"), "set content type");
        return response;
    };

    constexpr std::size_t connections = 3;
    cx::api::ServerOptions options;
    options.max_accepted = connections;
    options.max_in_flight = 2;
    options.connection.read_timeout = 5s;
    options.connection.write_timeout = 5s;
    options.connection.protocol = cx::http::ServerProtocol::http1;
    std::optional<cx::api::ServerReport> report;
    std::thread worker([&] {
        auto served = cx::api::serve_tls(*context, *listener, handler, {}, options);
        require(served, "serve TLS connections");
        report = *served;
    });

    for (std::size_t i = 0; i < connections; ++i)
        request_hello(client_context.get(), address);
    worker.join();
    require(report.has_value(), "receive server report");
    require(report->accepted == connections, "accepted connection count");
    require(report->succeeded == connections, "successful connection count");
    require(report->errors == 0, "no connection errors");
    require(!report->stopped, "completed without cancellation");
    require(calls.load(std::memory_order_relaxed) == connections, "handler call count");
    return 0;
}
