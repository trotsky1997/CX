// SPDX-License-Identifier: Apache-2.0
#include <cx/http/tls_server.hpp>
#include <cx/http/server_transport.hpp>

#include <openssl/bio.h>
#include <openssl/err.h>
#include <openssl/ssl.h>

#include <algorithm>
#include <chrono>
#include <climits>
#include <cstdint>
#include <memory>
#include <optional>
#include <type_traits>
#include <utility>

namespace cx::http {
namespace {

using Milliseconds = std::chrono::milliseconds;
using Clock = std::chrono::steady_clock;

struct ContextDeleter {
    void operator()(SSL_CTX* p) const noexcept { SSL_CTX_free(p); }
};
struct SessionDeleter {
    void operator()(SSL* p) const noexcept { SSL_free(p); }
};
struct BioDeleter {
    void operator()(BIO* p) const noexcept { BIO_free(p); }
};
struct BioMethodDeleter {
    void operator()(BIO_METHOD* p) const noexcept { BIO_meth_free(p); }
};
using ContextPtr = std::unique_ptr<SSL_CTX, ContextDeleter>;
using SessionPtr = std::unique_ptr<SSL, SessionDeleter>;
using BioPtr = std::unique_ptr<BIO, BioDeleter>;
using BioMethodPtr = std::unique_ptr<BIO_METHOD, BioMethodDeleter>;

ExchangeError tls_error(ExchangeErrorCode code, const char* operation, int native = 0) {
    return {code, operation, native};
}

// BIO callbacks borrow this state for the entire lifetime of the SSL session.
struct BioState {
    net::TcpStream& stream;
    std::optional<Clock::time_point> deadline;
    std::optional<net::NetError> error;
    bool eof = false;

    bool prepare(bool writing) {
        if (!deadline) return true;
        const auto now = Clock::now();
        if (now >= *deadline) return false;
        const auto remaining = std::chrono::ceil<Milliseconds>(*deadline - now);
        auto result = writing ? stream.set_write_timeout(remaining)
                              : stream.set_read_timeout(remaining);
        if (!result) {
            error = result.error();
            return false;
        }
        return true;
    }
};

int bio_create(BIO* bio) noexcept {
    BIO_set_init(bio, 0);
    BIO_set_data(bio, nullptr);
    BIO_set_shutdown(bio, 0);
    return 1;
}
int bio_destroy(BIO* bio) noexcept {
    if (!bio) return 0;
    BIO_set_data(bio, nullptr);
    BIO_set_init(bio, 0);
    return 1;
}
int bio_read(BIO* bio, char* data, int size) noexcept {
    BIO_clear_retry_flags(bio);
    auto* state = static_cast<BioState*>(BIO_get_data(bio));
    if (!state || !data || size <= 0) return 0;
    try {
        if (!state->prepare(false)) return -1;
        auto result = state->stream.read_some({reinterpret_cast<std::byte*>(data),
                                               static_cast<std::size_t>(size)});
        if (!result) {
            state->error = result.error();
            return -1;
        }
        const auto count = result->count;
        state->eof = count == 0;
        return static_cast<int>(count);
    } catch (...) {
        return -1;
    }
}
int bio_write(BIO* bio, const char* data, int size) noexcept {
    BIO_clear_retry_flags(bio);
    auto* state = static_cast<BioState*>(BIO_get_data(bio));
    if (!state || !data || size <= 0) return 0;
    try {
        if (!state->prepare(true)) return -1;
        auto result = state->stream.write_some({reinterpret_cast<const std::byte*>(data),
                                                static_cast<std::size_t>(size)});
        if (!result) {
            state->error = result.error();
            return -1;
        }
        return static_cast<int>(*result);
    } catch (...) {
        return -1;
    }
}
long bio_ctrl(BIO* bio, int command, long, void*) noexcept {
    switch (command) {
    case BIO_CTRL_FLUSH: return 1;
    case BIO_CTRL_EOF: {
        auto* state = static_cast<BioState*>(BIO_get_data(bio));
        return state && state->eof ? 1 : 0;
    }
    case BIO_CTRL_PENDING:
    case BIO_CTRL_WPENDING: return 0;
    default: return 0;
    }
}
const BIO_METHOD* tcp_bio_method() {
    static const BioMethodPtr method = [] {
        BioMethodPtr p(BIO_meth_new(BIO_get_new_index() | BIO_TYPE_SOURCE_SINK,
                                    "cx TCP stream"));
        if (!p || !BIO_meth_set_create(p.get(), bio_create) ||
            !BIO_meth_set_destroy(p.get(), bio_destroy) ||
            !BIO_meth_set_read(p.get(), bio_read) ||
            !BIO_meth_set_write(p.get(), bio_write) ||
            !BIO_meth_set_ctrl(p.get(), bio_ctrl)) return BioMethodPtr{};
        return p;
    }();
    return method.get();
}

int select_alpn(const unsigned char** out, unsigned char* outlen,
                const unsigned char* in, unsigned int inlen,
                const unsigned char* wanted, unsigned char wanted_len,
                bool required) noexcept {
    unsigned int pos = 0;
    while (pos < inlen) {
        const unsigned int len = in[pos++];
        if (!len || len > inlen - pos) return SSL_TLSEXT_ERR_ALERT_FATAL;
        if (len == wanted_len && std::equal(wanted, wanted + len, in + pos)) {
            *out = wanted;
            *outlen = wanted_len;
            return SSL_TLSEXT_ERR_OK;
        }
        pos += len;
    }
    return required ? SSL_TLSEXT_ERR_ALERT_FATAL : SSL_TLSEXT_ERR_NOACK;
}
int alpn_http1(SSL*, const unsigned char** out, unsigned char* outlen,
               const unsigned char* in, unsigned int inlen, void*) noexcept {
    static constexpr unsigned char name[] = "http/1.1";
    return select_alpn(out, outlen, in, inlen, name, sizeof(name) - 1, false);
}
int alpn_http2(SSL*, const unsigned char** out, unsigned char* outlen,
               const unsigned char* in, unsigned int inlen, void*) noexcept {
    static constexpr unsigned char name[] = "h2";
    return select_alpn(out, outlen, in, inlen, name, sizeof(name) - 1, true);
}

// io::Read is the TCP read result, with its byte count replaced by the TLS
// plaintext count. A zero count denotes a clean end of stream.
template<class Read>
Read make_read(std::size_t count) {
    Read result{};
    if constexpr (std::is_integral_v<Read>) return static_cast<Read>(count);
    else if constexpr (requires { result.bytes = count; }) result.bytes = count;
    else if constexpr (requires { result.count = count; }) result.count = count;
    else if constexpr (requires { result.n = count; }) result.n = count;
    else result.size = count;
    if constexpr (requires { result.eof = true; }) result.eof = count == 0;
    return result;
}

class TlsStream {
public:
    explicit TlsStream(net::TcpStream stream)
        : stream_(std::move(stream)), state_{stream_, {}, {}, false} {}
    TlsStream(const TlsStream&) = delete;
    TlsStream& operator=(const TlsStream&) = delete;

    Result<void, ExchangeError> accept(SSL_CTX* context, Milliseconds timeout,
                                       ServerProtocol protocol) {
        const auto* method = tcp_bio_method();
        if (!method) return std::unexpected(tls_error(ExchangeErrorCode::accept, "BIO_meth_new"));
        session_.reset(SSL_new(context));
        if (!session_) return std::unexpected(tls_error(ExchangeErrorCode::accept, "SSL_new"));
        BioPtr bio(BIO_new(method));
        if (!bio) return std::unexpected(tls_error(ExchangeErrorCode::accept, "BIO_new"));
        BIO_set_data(bio.get(), &state_);
        BIO_set_init(bio.get(), 1);
        BIO* shared = bio.release();
        SSL_set_bio(session_.get(), shared, shared);
        state_.deadline = Clock::now() + timeout;
        ERR_clear_error();
        const int result = SSL_accept(session_.get());
        if (result != 1) {
            const int error = SSL_get_error(session_.get(), result);
            return std::unexpected(tls_error(ExchangeErrorCode::accept, "SSL_accept",
                                            state_.error ? state_.error->native_error : error));
        }
        state_.deadline.reset();
        state_.error.reset();
        if (protocol == ServerProtocol::http2_prior_knowledge) {
            const unsigned char* selected = nullptr;
            unsigned int size = 0;
            SSL_get0_alpn_selected(session_.get(), &selected, &size);
            if (size != 2 || !selected || selected[0] != 'h' || selected[1] != '2')
                return std::unexpected(tls_error(ExchangeErrorCode::accept, "ALPN h2 required"));
        }
        return {};
    }

    Result<io::Read, net::NetError> read_some(MutableBytes bytes) {
        if (bytes.empty()) return make_read<io::Read>(0);
        state_.error.reset();
        ERR_clear_error();
        std::size_t count = 0;
        const int result = SSL_read_ex(session_.get(), bytes.data(), bytes.size(), &count);
        if (result == 1) return make_read<io::Read>(count);
        const int error = SSL_get_error(session_.get(), result);
        if (error == SSL_ERROR_ZERO_RETURN) return make_read<io::Read>(0);
        return std::unexpected(net_error("SSL_read_ex", error));
    }
    Result<std::size_t, net::NetError> write_some(Bytes bytes) {
        if (bytes.empty()) return std::size_t{0};
        state_.error.reset();
        ERR_clear_error();
        std::size_t count = 0;
        const int result = SSL_write_ex(session_.get(), bytes.data(), bytes.size(), &count);
        if (result == 1) return count;
        const int error = SSL_get_error(session_.get(), result);
        return std::unexpected(net_error("SSL_write_ex", error));
    }
    Result<void, net::NetError> set_read_timeout(Milliseconds timeout) {
        return stream_.set_read_timeout(timeout);
    }
    Result<void, net::NetError> set_write_timeout(Milliseconds timeout) {
        return stream_.set_write_timeout(timeout);
    }
    Result<void, net::NetError> shutdown_write() {
        if (!session_ || (SSL_get_shutdown(session_.get()) & SSL_SENT_SHUTDOWN)) return {};
        state_.error.reset();
        ERR_clear_error();
        const int result = SSL_shutdown(session_.get());
        // Zero means close_notify was sent. Do not wait for the peer to reply.
        if (result >= 0) return {};
        const int error = SSL_get_error(session_.get(), result);
        return std::unexpected(net_error("SSL_shutdown", error));
    }
    Result<void, net::NetError> close() {
        if (closed_) return {};
        auto shutdown = shutdown_write();
        closed_ = true;
        auto closed = stream_.close();
        if (!shutdown) return shutdown;
        return closed;
    }

private:
    net::NetError net_error(const char* operation, int error) const {
        if (state_.error) return *state_.error;
        return {"tls", operation, error};
    }
    net::TcpStream stream_;
    BioState state_;
    SessionPtr session_;
    bool closed_ = false;
};

} // namespace

struct TlsServerContext::Impl {
    ContextPtr context;
    Milliseconds handshake_timeout;
    ServerProtocol protocol;
};

Result<TlsServerContext, ExchangeError>
TlsServerContext::create(const TlsServerOptions& options) {
    if (options.certificate_chain.empty() || options.private_key.empty())
        return std::unexpected(tls_error(ExchangeErrorCode::invalid_request, "TLS certificate and key paths required"));
    if (options.handshake_timeout.count() <= 0 || options.handshake_timeout > std::chrono::hours(24))
        return std::unexpected(tls_error(ExchangeErrorCode::invalid_request, "invalid TLS handshake timeout"));
    if (options.protocol != ServerProtocol::http1 &&
        options.protocol != ServerProtocol::http2_prior_knowledge)
        return std::unexpected(tls_error(ExchangeErrorCode::invalid_request, "invalid TLS server protocol"));

    ERR_clear_error();
    ContextPtr context(SSL_CTX_new(TLS_server_method()));
    if (!context) return std::unexpected(tls_error(ExchangeErrorCode::accept, "SSL_CTX_new"));
    if (!SSL_CTX_set_min_proto_version(context.get(), TLS1_2_VERSION))
        return std::unexpected(tls_error(ExchangeErrorCode::accept, "SSL_CTX_set_min_proto_version"));
    SSL_CTX_set_options(context.get(), SSL_OP_NO_COMPRESSION);
    SSL_CTX_set_default_passwd_cb(context.get(), [](char*, int, int, void*) -> int { return 0; });
    const auto cert = options.certificate_chain.string();
    const auto key = options.private_key.string();
    if (SSL_CTX_use_certificate_chain_file(context.get(), cert.c_str()) != 1)
        return std::unexpected(tls_error(ExchangeErrorCode::accept, "SSL_CTX_use_certificate_chain_file"));
    if (SSL_CTX_use_PrivateKey_file(context.get(), key.c_str(), SSL_FILETYPE_PEM) != 1)
        return std::unexpected(tls_error(ExchangeErrorCode::accept, "SSL_CTX_use_PrivateKey_file"));
    if (SSL_CTX_check_private_key(context.get()) != 1)
        return std::unexpected(tls_error(ExchangeErrorCode::accept, "SSL_CTX_check_private_key"));
    SSL_CTX_set_alpn_select_cb(context.get(),
        options.protocol == ServerProtocol::http2_prior_knowledge ? alpn_http2 : alpn_http1, nullptr);
    auto impl = std::make_shared<Impl>(Impl{std::move(context), options.handshake_timeout, options.protocol});
    return TlsServerContext(std::move(impl));
}

Result<void, ExchangeError> TlsServerContext::serve(net::TcpStream stream,
                                                     const Handler& handler,
                                                     ServerOptions options) const {
    if (!impl_) return std::unexpected(tls_error(ExchangeErrorCode::accept, "empty TLS server context"));
    TlsStream tls_stream(std::move(stream));
    auto accepted = tls_stream.accept(impl_->context.get(), impl_->handshake_timeout, impl_->protocol);
    if (!accepted) return accepted;
    // The context selects the wire protocol, including when serve uses default options.
    options.protocol = impl_->protocol;
    if (options.read_timeout.count() == 0) options.read_timeout = impl_->handshake_timeout;
    if (options.write_timeout.count() == 0) options.write_timeout = impl_->handshake_timeout;
    if (options.read_timeout.count() < 0 || options.write_timeout.count() < 0)
        return std::unexpected(tls_error(ExchangeErrorCode::invalid_request, "negative TLS service timeout"));
    auto read_timeout = tls_stream.set_read_timeout(options.read_timeout);
    if (!read_timeout)
        return std::unexpected(tls_error(ExchangeErrorCode::read, read_timeout.error().operation.c_str(),
                                        read_timeout.error().native_error));
    auto write_timeout = tls_stream.set_write_timeout(options.write_timeout);
    if (!write_timeout)
        return std::unexpected(tls_error(ExchangeErrorCode::write, write_timeout.error().operation.c_str(),
                                        write_timeout.error().native_error));
    auto served = http::serve_connection(ServerTransport{tls_stream}, handler, options);
    auto closed = tls_stream.close();
    if (!served) return served;
    if (!closed)
        return std::unexpected(tls_error(ExchangeErrorCode::write, closed.error().operation.c_str(),
                                        closed.error().native_error));
    return {};
}

} // namespace cx::http
