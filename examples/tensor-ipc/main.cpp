// SPDX-License-Identifier: Apache-2.0
#include <nlohmann/json.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <expected>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

namespace tensor_ipc {
using Json = nlohmann::json;
inline constexpr std::size_t max_dim = 32;
inline constexpr std::size_t max_payload = 64 * 1024;

struct Failure {
    std::string code;
    std::string message;
};

template<class T> using Result = std::expected<T, Failure>;
inline std::unexpected<Failure> fail(std::string code, std::string message) {
    return std::unexpected(Failure{std::move(code), std::move(message)});
}

struct Request {
    std::size_t rows, inner, cols;
    std::vector<float> left, right;
};
struct Reply {
    std::size_t rows, cols;
    std::vector<float> values;
};

inline Result<std::size_t> dimension(const Json& value) {
    if (!value.is_number_integer()) return fail("shape", "Dimensions must be integers");
    if (value.is_number_unsigned()) {
        auto n = value.get<std::uint64_t>();
        if (n == 0 || n > max_dim) return fail("shape", "Dimension outside 1..32");
        return static_cast<std::size_t>(n);
    }
    auto n = value.get<std::int64_t>();
    if (n <= 0 || n > static_cast<std::int64_t>(max_dim))
        return fail("shape", "Dimension outside 1..32");
    return static_cast<std::size_t>(n);
}

inline Result<std::vector<float>> vector_field(const Json& value, std::size_t count) {
    if (!value.is_array() || value.size() != count || count > max_dim * max_dim)
        return fail("shape", "Vector length does not match shape");
    std::vector<float> out;
    out.reserve(count);
    for (const auto& item : value) {
        if (!item.is_number()) return fail("value", "Expected numeric values");
        const double x = item.get<double>();
        if (!std::isfinite(x) || std::abs(x) > std::numeric_limits<float>::max())
            return fail("value", "Value outside finite f32 range");
        out.push_back(static_cast<float>(x));
    }
    return out;
}

inline Result<Request> parse_request(const Json& j) {
    if (!j.is_object() || !j.contains("rows") || !j.contains("inner") ||
        !j.contains("cols") || !j.contains("left") || !j.contains("right"))
        return fail("schema", "Missing request fields");
    auto m = dimension(j.at("rows")), k = dimension(j.at("inner")), n = dimension(j.at("cols"));
    if (!m) return std::unexpected(m.error());
    if (!k) return std::unexpected(k.error());
    if (!n) return std::unexpected(n.error());
    auto a = vector_field(j.at("left"), *m * *k);
    auto b = vector_field(j.at("right"), *k * *n);
    if (!a) return std::unexpected(a.error());
    if (!b) return std::unexpected(b.error());
    return Request{*m, *k, *n, std::move(*a), std::move(*b)};
}

inline Json to_json(const Request& r) {
    return {{"rows", r.rows}, {"inner", r.inner}, {"cols", r.cols},
            {"left", r.left}, {"right", r.right}};
}
inline Json to_json(const Reply& r) {
    return {{"rows", r.rows}, {"cols", r.cols}, {"values", r.values}};
}
inline Json to_json(const Failure& e) {
    return {{"code", e.code}, {"message", e.message}};
}
inline Result<Reply> parse_reply(const Json& j) {
    if (!j.is_object() || !j.contains("rows") || !j.contains("cols") || !j.contains("values"))
        return fail("schema", "Missing reply fields");
    auto m = dimension(j.at("rows")), n = dimension(j.at("cols"));
    if (!m) return std::unexpected(m.error());
    if (!n) return std::unexpected(n.error());
    auto values = vector_field(j.at("values"), *m * *n);
    if (!values) return std::unexpected(values.error());
    return Reply{*m, *n, std::move(*values)};
}

// Pure model arithmetic, also used as a reference for the tensor implementation.
inline Result<Reply> reference_product(const Request& input) {
    auto r = parse_request(to_json(input));
    if (!r) return std::unexpected(r.error());
    Reply out{r->rows, r->cols, std::vector<float>(r->rows * r->cols)};
    for (std::size_t i = 0; i < r->rows; ++i)
        for (std::size_t j = 0; j < r->cols; ++j) {
            float sum = 0;
            for (std::size_t k = 0; k < r->inner; ++k)
                sum += r->left[i * r->inner + k] * r->right[k * r->cols + j];
            if (!std::isfinite(sum)) return fail("overflow", "Non-finite product");
            out.values[i * r->cols + j] = sum;
        }
    return out;
}
} // namespace tensor_ipc

#ifndef CX_TENSOR_IPC_MODEL_ONLY
#include <cx/ipc/endpoint.hpp>
#include <cx/ipc/frame.hpp>
#include <cx/tensor/matmul.hpp>
#include <chrono>
#include <iostream>
#include <span>

namespace {
using namespace tensor_ipc;
using namespace std::chrono_literals;
namespace ipc = cx::ipc;
namespace ten = cx::tensor;
constexpr ipc::FrameLimits limits{max_payload, 4};
constexpr auto timeout = 10s;

Result<Reply> compute(const Request& input) {
    auto r = parse_request(to_json(input));
    if (!r) return std::unexpected(r.error());
    auto a = ten::Tensor::allocate(ten::DType::f32, ten::Shape{r->rows, r->inner}, max_dim * max_dim * sizeof(float));
    auto b = ten::Tensor::allocate(ten::DType::f32, ten::Shape{r->inner, r->cols}, max_dim * max_dim * sizeof(float));
    if (!a || !b) return fail("tensor_allocate", "Input allocation failed");
    for (std::size_t i = 0; i < r->rows; ++i)
        for (std::size_t k = 0; k < r->inner; ++k) {
            const std::array<std::size_t, 2> index{i, k};
            if (!ten::write_f32(a->view(), index, r->left[i * r->inner + k]))
                return fail("tensor_write", "Left input write failed");
        }
    for (std::size_t k = 0; k < r->inner; ++k)
        for (std::size_t j = 0; j < r->cols; ++j) {
            const std::array<std::size_t, 2> index{k, j};
            if (!ten::write_f32(b->view(), index, r->right[k * r->cols + j]))
                return fail("tensor_write", "Right input write failed");
        }
    auto product = ten::matmul(a->view(), b->view(), max_dim * max_dim * sizeof(float));
    if (!product) return fail("tensor_matmul", "Matrix multiplication failed");
    const auto& owner = *product;
    Reply reply{r->rows, r->cols, {}};
    reply.values.reserve(r->rows * r->cols);
    for (std::size_t i = 0; i < r->rows; ++i)
        for (std::size_t j = 0; j < r->cols; ++j) {
            const std::array<std::size_t, 2> index{i, j};
            auto value = ten::read_f32(owner.view(), index);
            if (!value) return fail("tensor_read", "Output read failed");
            if (!std::isfinite(*value)) return fail("overflow", "Non-finite product");
            reply.values.push_back(*value);
        }
    return reply;
}

// The wire model owns its JSON bytes through Frame::payload.
ipc::Frame frame_for(const Json& value, ipc::FrameKind kind, std::uint64_t id) {
    const std::string text = value.dump();
    const auto bytes = std::as_bytes(std::span{text.data(), text.size()});
    return {kind, ipc::PayloadFormat::json, id, cx::Buffer::copy(bytes)};
}
Result<Json> decode(const ipc::Frame& frame) {
    if (frame.format != ipc::PayloadFormat::json || frame.payload.size() > max_payload)
        return fail("format", "Expected bounded JSON payload");
    const auto bytes = frame.payload.bytes();
    if (bytes.empty()) return fail("json", "Empty JSON payload");
    auto j = Json::parse(reinterpret_cast<const char*>(bytes.data()),
                         reinterpret_cast<const char*>(bytes.data()) + bytes.size(), nullptr, false);
    if (j.is_discarded()) return fail("json", "Malformed JSON");
    return j;
}
int report(std::string_view code, std::string_view message) {
    std::cerr << Json{{"code", code}, {"message", message}}.dump() << '\n';
    return 1;
}
int transport_error(const ipc::Error& e) {
    return report("transport", e.operation + ": " + e.message);
}
auto local_endpoint() {
#ifdef _WIN32
    return ipc::Endpoint::named_pipe("cx-tensor-ipc-example");
#else
    return ipc::Endpoint::unix_socket("/tmp/cx-tensor-ipc-example.sock");
#endif
}

int server(const ipc::Endpoint& endpoint) {
    auto listener = ipc::Listener::listen(endpoint);
    if (!listener) return transport_error(listener.error());
    auto connection = listener->accept();
    if (!connection) return transport_error(connection.error());
    ipc::MessageStream stream{std::move(*connection), limits};
    auto incoming = stream.receive_for(timeout);
    if (!incoming) return transport_error(incoming.error());
    if (!*incoming) return report("eof", "Client disconnected");
    auto& frame = **incoming;
    const auto id = frame.id;
    Result<Reply> result = fail("kind", "Expected request frame with nonzero correlation ID");
    if (frame.kind == ipc::FrameKind::request && id != 0) {
        auto json = decode(frame);
        if (!json) result = std::unexpected(json.error());
        else {
            auto request = parse_request(*json);
            if (!request) result = std::unexpected(request.error());
            else result = compute(*request);
        }
    }
    auto reply = result ? frame_for(to_json(*result), ipc::FrameKind::response, id)
                        : frame_for(to_json(result.error()), ipc::FrameKind::error, id);
    auto sent = stream.send_for(reply, timeout);
    if (!sent) return transport_error(sent.error());
    stream.close();
    listener->close();
    if (!result) {
        std::cerr << to_json(result.error()).dump() << '\n';
        return 1;
    }
    return 0;
}

int client(const ipc::Endpoint& endpoint) {
    auto connection = ipc::Connection::connect(endpoint);
    if (!connection) return transport_error(connection.error());
    ipc::MessageStream stream{std::move(*connection), limits};
    const Request request{2, 3, 2, {1, -2, 3, 4, 0.5F, -1}, {2, 1, -1, 3, 0.5F, 2}};
    constexpr std::uint64_t id = 1;
    auto outgoing = frame_for(to_json(request), ipc::FrameKind::request, id);
    auto sent = stream.send_for(outgoing, timeout);
    if (!sent) return transport_error(sent.error());
    auto incoming = stream.receive_for(timeout);
    if (!incoming) return transport_error(incoming.error());
    if (!*incoming) return report("eof", "Server disconnected");
    const auto& frame = **incoming;
    if (frame.id != id) return report("correlation", "Unexpected response ID");
    auto json = decode(frame);
    if (!json) return report(json.error().code, json.error().message);
    if (frame.kind == ipc::FrameKind::error) {
        if (!json->is_object() || !json->contains("code") || !json->contains("message") ||
            !json->at("code").is_string() || !json->at("message").is_string())
            return report("schema", "Malformed error response");
        return report(json->at("code").get<std::string>(), json->at("message").get<std::string>());
    }
    if (frame.kind != ipc::FrameKind::response) return report("kind", "Expected response");
    auto reply = parse_reply(*json);
    if (!reply) return report(reply.error().code, reply.error().message);
    if (reply->rows != request.rows || reply->cols != request.cols)
        return report("shape", "Unexpected output shape");
    std::cout << to_json(*reply).dump() << '\n';
    stream.close();
    return 0;
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 2 || (std::string_view{argv[1]} != "server" && std::string_view{argv[1]} != "client"))
        return report("usage", "cx-tensor-ipc <server|client>");
    auto endpoint = local_endpoint();
    if (!endpoint) return transport_error(endpoint.error());
    return std::string_view{argv[1]} == "server" ? server(*endpoint) : client(*endpoint);
}
#endif
