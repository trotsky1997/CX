// SPDX-License-Identifier: Apache-2.0
#include "native_common.ipp"

namespace cx::net {
struct DatagramSocket::Impl { detail::NativeSocket socket = detail::invalid_socket; };
DatagramSocket::DatagramSocket() noexcept = default;
DatagramSocket::DatagramSocket(std::unique_ptr<Impl> p) noexcept : impl_(std::move(p)) {}
DatagramSocket::~DatagramSocket() { (void)close(); }
DatagramSocket::DatagramSocket(DatagramSocket&&) noexcept = default;
DatagramSocket& DatagramSocket::operator=(DatagramSocket&& other) noexcept { if (this != &other) { (void)close(); impl_ = std::move(other.impl_); } return *this; }
Result<DatagramSocket, NetError> bind_udp(Endpoint endpoint) {
    int init = 0; if (detail::init_error(init)) return std::unexpected(detail::error("startup", init, "startup_failed"));
    sockaddr_storage a{}; socklen_t n = 0;
    if (!detail::to_sockaddr(endpoint, a, n)) return std::unexpected(detail::error("bind_udp", 0, "unsupported_address_family"));
    auto s = detail::make_socket(a.ss_family, SOCK_DGRAM);
    if (s == detail::invalid_socket) return std::unexpected(detail::error("socket", detail::last_error(), "socket_failed"));
    if (::bind(s, reinterpret_cast<sockaddr*>(&a), n) != 0) { int e = detail::last_error(); detail::close_socket(s); return std::unexpected(detail::error("bind_udp", e, "bind_failed")); }
    auto p = std::make_unique<DatagramSocket::Impl>(); p->socket = s; return DatagramSocket(std::move(p));
}
Result<std::size_t, NetError> DatagramSocket::send_to(Bytes data, Endpoint destination) {
    if (!impl_ || impl_->socket == detail::invalid_socket) return std::unexpected(detail::error("send_to", 0, "closed"));
    sockaddr_storage a{}; socklen_t n = 0;
    if (!detail::to_sockaddr(destination, a, n)) return std::unexpected(detail::error("send_to", 0, "unsupported_address_family"));
    if (data.size() > static_cast<std::size_t>(INT_MAX)) return std::unexpected(detail::error("send_to", 0, "datagram_too_large"));
#ifdef _WIN32
    int r = ::sendto(impl_->socket, reinterpret_cast<const char*>(data.data()), static_cast<int>(data.size()), 0, reinterpret_cast<sockaddr*>(&a), n);
#else
    ssize_t r = ::sendto(impl_->socket, data.data(), data.size(), 0, reinterpret_cast<sockaddr*>(&a), n);
#endif
    if (r < 0) return std::unexpected(detail::error("send_to", detail::last_error(), "send_failed"));
    return static_cast<std::size_t>(r);
}
Result<DatagramRead, NetError> DatagramSocket::recv_from(MutableBytes out) {
    if (!impl_ || impl_->socket == detail::invalid_socket) return std::unexpected(detail::error("recv_from", 0, "closed"));
    if (out.empty()) return std::unexpected(detail::error("recv_from", 0, "empty_buffer"));
    sockaddr_storage a{}; socklen_t n = sizeof(a);
#ifdef _WIN32
    int r = ::recvfrom(impl_->socket, reinterpret_cast<char*>(out.data()), static_cast<int>(std::min<std::size_t>(out.size(), INT_MAX)), 0, reinterpret_cast<sockaddr*>(&a), &n);
    if (r == SOCKET_ERROR) {
        int e = detail::last_error();
        if (e == WSAEMSGSIZE) return std::unexpected(detail::error("recv_from", e, "datagram_truncated"));
        return std::unexpected(detail::error("recv_from", e, "receive_failed"));
    }
    bool truncated = false;
#else
    iovec iov{out.data(), out.size()};
    msghdr msg{}; msg.msg_name = &a; msg.msg_namelen = n; msg.msg_iov = &iov; msg.msg_iovlen = 1;
    ssize_t r = ::recvmsg(impl_->socket, &msg, MSG_TRUNC);
    if (r < 0) return std::unexpected(detail::error("recv_from", detail::last_error(), "receive_failed"));
    bool truncated = (msg.msg_flags & MSG_TRUNC) != 0 || static_cast<std::size_t>(r) > out.size();
    n = msg.msg_namelen;
#endif
    auto source = detail::from_sockaddr(a);
    if (!source) return std::unexpected(source.error());
    DatagramRead result;
    result.count = std::min<std::size_t>(static_cast<std::size_t>(r), out.size());
    result.source = std::move(*source);
    result.truncated = truncated;
#ifndef _WIN32
    result.original_length_known = true;
    result.original_length = static_cast<std::size_t>(r);
#endif
    return result;
}
Result<Endpoint, NetError> DatagramSocket::local_endpoint() const {
    if (!impl_ || impl_->socket == detail::invalid_socket) return std::unexpected(detail::error("local_endpoint", 0, "closed"));
    sockaddr_storage a{}; socklen_t n = sizeof(a);
    if (getsockname(impl_->socket, reinterpret_cast<sockaddr*>(&a), &n) != 0) return std::unexpected(detail::error("local_endpoint", detail::last_error(), "socket_query_failed"));
    return detail::from_sockaddr(a);
}
Result<void, NetError> DatagramSocket::close() {
    if (impl_ && impl_->socket != detail::invalid_socket) { detail::close_socket(impl_->socket); impl_->socket = detail::invalid_socket; }
    return {};
}
} // namespace cx::net
