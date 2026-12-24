// SPDX-License-Identifier: Apache-2.0
#include <cx/http/tls_server.hpp>
#include <cx/http/http2_frame.hpp>
#include <cx/http/hpack.hpp>
#include <cx/net/tcp.hpp>

#include <openssl/ssl.h>
#include <openssl/bio.h>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace {
template<class T>
void require(const T& condition, const char* message) {
    if (!static_cast<bool>(condition)) {
        std::fprintf(stderr, "TLS HTTP/2 loopback test failed: %s\n", message);
        std::abort();
    }
}

struct ContextDeleter {
    void operator()(SSL_CTX* context) const noexcept { SSL_CTX_free(context); }
};
struct BioDeleter {
    void operator()(BIO* bio) const noexcept { BIO_free_all(bio); }
};

void write_all(SSL* ssl, cx::Bytes data) {
    while (!data.empty()) {
        const auto size = data.size() > 16384 ? 16384 : data.size();
        const int count = SSL_write(ssl, data.data(), static_cast<int>(size));
        require(count > 0, "write TLS application data");
        data = data.subspan(static_cast<std::size_t>(count));
    }
}

void write_frame(SSL* ssl, const cx::http::Http2Frame& frame) {
    auto wire = cx::http::encode_http2_frame(frame);
    require(wire, "encode HTTP/2 frame");
    write_all(ssl, *wire);
}
}

int main(int argc, char** argv) {
    using namespace std::chrono_literals;
    if (argc != 3) {
        std::fprintf(stderr, "Usage: %s CERT KEY\n", argv[0]);
        return 2;
    }

    cx::http::TlsServerOptions tls_options{};
    tls_options.certificate_chain = std::filesystem::path(argv[1]);
    tls_options.private_key = std::filesystem::path(argv[2]);
    tls_options.handshake_timeout = 5s;
    tls_options.protocol = cx::http::ServerProtocol::http2_prior_knowledge;
    auto context = cx::http::TlsServerContext::create(tls_options);
    require(context, "create HTTP/2 TLS server context");

    auto listener = cx::net::listen(cx::net::Endpoint::from_ipv4(
        {std::byte{127}, std::byte{0}, std::byte{0}, std::byte{1}}, 0));
    require(listener, "listen on loopback");
    auto endpoint = listener->local_endpoint();
    require(endpoint && endpoint->port() != 0, "get assigned loopback port");

    std::unique_ptr<SSL_CTX, ContextDeleter> client_context(
        SSL_CTX_new(TLS_client_method()));
    require(client_context, "create client TLS context");
    SSL_CTX_set_verify(client_context.get(), SSL_VERIFY_PEER, nullptr);
    require(SSL_CTX_load_verify_locations(client_context.get(), argv[1], nullptr) == 1,
            "load test certificate trust");

    std::unique_ptr<BIO, BioDeleter> client(BIO_new_ssl_connect(client_context.get()));
    require(client, "create SSL connection BIO");
    SSL* ssl = nullptr;
    BIO_get_ssl(client.get(), &ssl);
    require(ssl, "get client SSL");
    require(SSL_set1_host(ssl, "localhost") == 1, "set verified hostname");
    require(SSL_set_tlsext_host_name(ssl, "localhost") == 1, "set server name");
    constexpr std::array<unsigned char, 3> alpn{{2, 'h', '2'}};
    require(SSL_set_alpn_protos(ssl, alpn.data(), static_cast<unsigned int>(alpn.size())) == 0,
            "offer h2 through ALPN");
    const auto address = std::string("127.0.0.1:") + std::to_string(endpoint->port());
    require(BIO_set_conn_hostname(client.get(), address.c_str()) == 1,
            "set loopback address");

    cx::http::ServerOptions server_options{};
    server_options.protocol = cx::http::ServerProtocol::http2_prior_knowledge;
    server_options.read_timeout = 5s;
    server_options.write_timeout = 5s;
    const cx::http::Handler handler = [](const cx::http::Request& request) {
        require(request.method == "GET" && request.target == "/hello" &&
                request.version == "HTTP/2.0", "receive HTTP/2 GET");
        require(request.body.empty(), "receive empty request body");
        cx::http::Response response;
        response.status = 200;
        constexpr std::string_view body = "hello over TLS HTTP/2";
        for (char c : body) response.body.push_back(static_cast<std::byte>(c));
        require(response.headers.set("Content-Type", "text/plain"), "set content type");
        return response;
    };

    std::thread worker([&] {
        auto accepted = listener->accept_until(std::chrono::steady_clock::now() + 10s);
        require(accepted, "accept one connection");
        auto served = context->serve(std::move(*accepted), handler, server_options);
        require(served, "serve TLS HTTP/2 connection");
    });

    require(BIO_do_connect(client.get()) == 1, "connect to loopback");
    require(BIO_do_handshake(client.get()) == 1, "complete verified TLS handshake");
    require(SSL_get_verify_result(ssl) == X509_V_OK, "verify peer certificate");
    const unsigned char* selected = nullptr;
    unsigned int selected_size = 0;
    SSL_get0_alpn_selected(ssl, &selected, &selected_size);
    require(selected && selected_size == 2 && selected[0] == 'h' && selected[1] == '2',
            "negotiate h2 through ALPN");

    constexpr std::string_view preface = cx::http::http2_client_preface;
    write_all(ssl, std::as_bytes(std::span(preface.data(), preface.size())));
    cx::http::Http2Frame settings;
    settings.type = 4;
    write_frame(ssl, settings);

    cx::http::hpack::Encoder encoder;
    encoder.use_huffman();
    const std::array<cx::http::hpack::Field, 4> fields{{
        {":method", "GET"}, {":scheme", "https"},
        {":path", "/hello"}, {":authority", "localhost"}
    }};
    auto encoded = encoder.encode(fields);
    require(encoded, "encode request headers");
    cx::http::Http2Frame headers;
    headers.type = 1;
    headers.stream_id = 1;
    headers.flags = 0x05; // END_HEADERS | END_STREAM
    for (auto byte : *encoded) headers.payload.push_back(static_cast<std::byte>(byte));
    write_frame(ssl, headers);

    cx::http::Http2FrameDecoder decoder;
    cx::http::hpack::Decoder response_headers;
    cx::http::hpack::Block header_block;
    std::vector<std::byte> body;
    bool received_settings = false;
    bool received_settings_ack = false;
    bool awaiting_continuation = false;
    bool received_headers = false;
    bool status_ok = false;
    bool content_type_ok = false;
    bool end_stream = false;
    bool header_end_stream = false;
    std::size_t total_bytes = 0;

    while (!end_stream) {
        std::array<std::byte, 1024> buffer{};
        const int count = SSL_read(ssl, buffer.data(), static_cast<int>(buffer.size()));
        require(count > 0, "read HTTP/2 response over TLS");
        total_bytes += static_cast<std::size_t>(count);
        require(total_bytes <= 65536, "response size limit");
        require(decoder.feed(cx::Bytes(buffer.data(), static_cast<std::size_t>(count))),
                "decode HTTP/2 frames");
        while (decoder.has_frame()) {
            auto frame = decoder.take_frame();
            require(frame, "take HTTP/2 frame");
            if (awaiting_continuation) {
                require(frame->type == 9 && frame->stream_id == 1,
                        "receive contiguous header continuation");
            }
            if (frame->type == 4) {
                require(frame->stream_id == 0, "settings on connection stream");
                if (frame->flags & 0x01) {
                    require(frame->payload.empty(), "settings ACK has empty payload");
                    received_settings_ack = true;
                } else {
                    require(frame->payload.size() % 6 == 0, "settings payload size");
                    received_settings = true;
                    cx::http::Http2Frame ack;
                    ack.type = 4;
                    ack.flags = 0x01;
                    write_frame(ssl, ack);
                }
            } else if (frame->type == 1 || frame->type == 9) {
                require(frame->stream_id == 1, "response headers on request stream");
                if (frame->type == 1) {
                    require(!received_headers && !awaiting_continuation, "first response headers");
                    require((frame->flags & 0x28) == 0, "unadorned response headers");
                    header_end_stream = (frame->flags & 0x01) != 0;
                } else {
                    require(awaiting_continuation, "unexpected continuation");
                }
                for (auto byte : frame->payload) {
                    header_block.push_back(std::to_integer<std::uint8_t>(byte));
                }
                awaiting_continuation = (frame->flags & 0x04) == 0;
                if (!awaiting_continuation) {
                    auto decoded = response_headers.decode(header_block);
                    require(decoded, "decode response HPACK block");
                    for (const auto& field : *decoded) {
                        if (field.name == ":status" && field.value == "200") status_ok = true;
                        if (field.name == "content-type" && field.value == "text/plain") {
                            content_type_ok = true;
                        }
                    }
                    received_headers = true;
                    end_stream = header_end_stream;
                    header_block.clear();
                }
            } else if (frame->type == 0) {
                require(frame->stream_id == 1 && received_headers, "response DATA on request stream");
                require((frame->flags & 0x08) == 0, "unadorned response DATA");
                body.insert(body.end(), frame->payload.begin(), frame->payload.end());
                end_stream = (frame->flags & 0x01) != 0;
            } else if (frame->type == 7) {
                require(frame->stream_id == 0 && frame->payload.size() >= 8, "GOAWAY on connection stream");
                const auto word = [&](std::size_t offset) {
                    std::uint32_t value = 0;
                    for (std::size_t i = 0; i < 4; ++i)
                        value = (value << 8) | std::to_integer<std::uint32_t>(frame->payload[offset + i]);
                    return value;
                };
                require(word(4) == 0 && (word(0) & 0x7fffffffu) >= 1,
                        "graceful GOAWAY includes the accepted request");
            } else if (frame->type == 3) {
                require(false, "server reset the request stream");
            }
        }
    }

    require(received_settings, "receive server SETTINGS");
    require(received_settings_ack, "receive acknowledgment of client SETTINGS");
    require(received_headers && status_ok, "receive HTTP status 200");
    require(content_type_ok, "receive text/plain content type");
    constexpr std::string_view expected_body = "hello over TLS HTTP/2";
    require(body.size() == expected_body.size(), "response body length");
    for (std::size_t i = 0; i < body.size(); ++i) {
        require(body[i] == static_cast<std::byte>(expected_body[i]), "response body content");
    }

    client.reset();
    worker.join();
    return 0;
}
