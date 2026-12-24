import cx.core;
import cx.app;

#include <array>
#include <cassert>
#include <cstddef>
#include <span>
#include <string_view>
#include <utility>

namespace {

int child_mode(int argc, char **argv) {
    // The parent passes arguments containing spaces and UTF-8. Check that each
    // value arrives as one unchanged argument, without shell interpretation.
    if (argc != 4 || std::string_view(argv[2]) != "two words" ||
        std::string_view(argv[3]) != "café 雪") {
        return 41;
    }
    return 23;
}

void test_process_explicit_argv(const char *executable) {
    using namespace cx::app;

    ProcessCommand command{
        Text{std::string_view(executable)},
        {Text{std::string_view("--cx-app-test-child")},
         Text{std::string_view("two words")},
         Text{std::string_view("café 雪")}},
        std::nullopt};

    auto result = run(command);
    assert(result.has_value());
    assert(result->exited());
    assert(result->value == 23);
}

void test_pipe_lifecycle() {
    using namespace cx::app;

    auto made = make_pipe();
    assert(made.has_value());
    Pipe pipe = std::move(*made);
    assert(pipe.reader.is_open());
    assert(pipe.writer.is_open());
    assert(pipe.reader.state() == PipeEndpointState::open);
    assert(pipe.writer.state() == PipeEndpointState::open);

    constexpr std::string_view message = "pipe payload: café 雪";
    const auto source = std::as_bytes(std::span(message.data(), message.size()));
    auto written = pipe.writer.write_some(Bytes{source.data(), source.size()});
    assert(written.has_value());
    assert(*written == message.size());

    // Closing the writer makes the next read report EOF after the queued bytes.
    auto writer_closed = pipe.writer.close();
    assert(writer_closed.has_value());
    assert(pipe.writer.state() == PipeEndpointState::closed);

    std::array<std::byte, 128> storage{};
    auto read = pipe.reader.read_some(MutableBytes{storage.data(), storage.size()});
    assert(read.has_value());
    assert(read->size() == message.size());
    for (std::size_t i = 0; i < message.size(); ++i) {
        assert(storage[i] == static_cast<std::byte>(
            static_cast<unsigned char>(message[i])));
    }

    auto eof = pipe.reader.read_some(MutableBytes{storage.data(), storage.size()});
    assert(eof.has_value());
    assert(eof->empty());

    auto reader_closed = pipe.reader.close();
    assert(reader_closed.has_value());
    assert(pipe.reader.state() == PipeEndpointState::closed);

    auto closed_read = pipe.reader.read_some(MutableBytes{storage.data(), storage.size()});
    assert(!closed_read.has_value());
    assert(closed_read.error().kind() == PipeErrorKind::closed);
    assert(closed_read.error().operation_id() == PipeOperation::read_some);
    assert(closed_read.error().domain() == "cx.app.pipe");
    assert(closed_read.error().code() == "cx.app.pipe.closed");
}

} // namespace

int main(int argc, char **argv) {
    if (argc > 1 && std::string_view(argv[1]) == "--cx-app-test-child") {
        return child_mode(argc, argv);
    }

    assert(argc > 0);
    test_process_explicit_argv(argv[0]);
    test_pipe_lifecycle();
    return 0;
}
