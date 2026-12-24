// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/http/exchange.hpp>
#include <chrono>
#include <filesystem>
#include <memory>

namespace cx::http {

struct TlsServerOptions {
    std::filesystem::path certificate_chain;
    std::filesystem::path private_key;
    std::chrono::milliseconds handshake_timeout{10'000};
    ServerProtocol protocol = ServerProtocol::http1;
};

// Copies share the configured SSL_CTX. Each serve call owns a separate SSL
// session and takes ownership of its TCP stream.
class TlsServerContext {
public:
    [[nodiscard]] static Result<TlsServerContext, ExchangeError>
    create(const TlsServerOptions& options);

    Result<void, ExchangeError> serve(net::TcpStream stream,
                                      const Handler& handler,
                                      ServerOptions options = {}) const;

private:
    struct Impl;
    explicit TlsServerContext(std::shared_ptr<const Impl> impl)
        : impl_(std::move(impl)) {}
    std::shared_ptr<const Impl> impl_;
};

} // namespace cx::http
