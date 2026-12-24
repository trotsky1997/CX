// SPDX-License-Identifier: Apache-2.0
#include "capnp_rpc_standard_stream.hpp"
#include <algorithm>
#include <array>
#include <ios>

namespace cx::model::capnp::rpc::standard {
namespace {
constexpr std::size_t transfer_size = 4096;
wire::Error io_error(std::string_view message) {
    return {wire::ErrorCode::io_error, {}, message};
}
}

StandardStream::StandardStream(std::istream& input, std::ostream& output, wire::Limits limits)
    : reader_(&input), writer_(&output), read_(&read_standard), write_(&write_standard),
      limits_(limits), decoder_(false, limits) {}

wire::Result<io::Read> StandardStream::read_standard(void* endpoint, ::cx::MutableBytes bytes) {
    auto& input = *static_cast<std::istream*>(endpoint);
    if (bytes.empty()) return io::Read{0, false};
    // read() can throw on ordinary EOF when the stream has an exception mask.
    try {
        input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    } catch (const std::ios_base::failure&) {
        if (!input.eof() || input.bad())
            return std::unexpected(io_error("Standard stream read failed"));
    } catch (...) {
        return std::unexpected(io_error("Standard stream read failed"));
    }
    if (input.bad() || (input.fail() && !input.eof()))
        return std::unexpected(io_error("Standard stream read failed"));
    return io::Read{static_cast<std::size_t>(input.gcount()), input.eof()};
}

wire::Result<std::size_t> StandardStream::write_standard(void* endpoint, ::cx::Bytes bytes) {
    auto& output = *static_cast<std::ostream*>(endpoint);
    if (bytes.empty()) return std::size_t{0};
    try {
        output.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    } catch (...) {
        return std::unexpected(io_error("Standard stream write failed"));
    }
    if (!output) return std::unexpected(io_error("Standard stream write failed"));
    return bytes.size();
}

wire::Result<std::optional<Message>> StandardStream::next() {
    if (read_failed_) return std::unexpected(io_error("Receive stream has failed"));
    std::array<std::byte, transfer_size> scratch{};
    for (;;) {
        auto frame = decoder_.next();
        if (!frame) {
            read_failed_ = true;
            return std::unexpected(frame.error());
        }
        if (*frame) {
            auto message = decode_message((*frame)->bytes(), limits_);
            if (!message) {
                read_failed_ = true;
                return std::unexpected(message.error());
            }
            return std::optional<Message>{std::move(*message)};
        }
        if (eof_) return std::optional<Message>{};
        auto step = read_(reader_, ::cx::MutableBytes{scratch.data(), scratch.size()});
        if (!step) {
            read_failed_ = true;
            return std::unexpected(step.error());
        }
        if (step->count > scratch.size() || (step->count == 0 && !step->eof)) {
            read_failed_ = true;
            return std::unexpected(io_error("Invalid or stalled stream read"));
        }
        if (step->count != 0) {
            auto fed = decoder_.feed(::cx::Bytes{scratch.data(), step->count});
            if (!fed) {
                read_failed_ = true;
                return std::unexpected(fed.error());
            }
        }
        if (step->eof) {
            eof_ = true;
            auto finished = decoder_.finish_input();
            if (!finished) {
                read_failed_ = true;
                return std::unexpected(finished.error());
            }
        }
    }
}

wire::Result<void> StandardStream::send(const Message& message) {
    if (write_failed_) return std::unexpected(io_error("Send stream has failed"));
    auto encoded = encode_message(message, limits_);
    if (!encoded) return std::unexpected(encoded.error());
    auto remaining = encoded->bytes();
    while (!remaining.empty()) {
        const auto count = std::min(remaining.size(), transfer_size);
        auto step = write_(writer_, remaining.first(count));
        if (!step) {
            write_failed_ = true;
            return std::unexpected(step.error());
        }
        if (*step == 0 || *step > count) {
            write_failed_ = true;
            return std::unexpected(io_error("Invalid or stalled stream write"));
        }
        remaining = remaining.subspan(*step);
    }
    return {};
}
} // namespace cx::model::capnp::rpc::standard
