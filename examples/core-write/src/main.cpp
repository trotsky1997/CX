import cx.fs;
import cx.core.model;

namespace model = cx::model;

struct Document {
    cx::Text content;
    cx::Path path;
    static constexpr auto cx_fields() {
        return model::fields(
            model::field<&Document::content>("content").length(5, 5),
            model::field<&Document::path>("path"));
    }
};

int main() {
    auto config = model::validate_json<Document>(
        R"({"content":"A\u0000小满🚀","path":".cx/core-write-小满.bin"})");
    if (!config || config->content.code_points() != 5) return 1;
    auto path_text = config->path.to_text();
    if (!path_text || path_text->utf8().compare(".cx/core-write-小满.bin") != 0) return 2;

    const auto expected_size = config->content.byte_size();
    // A bounded memory endpoint demonstrates the same confirmed-prefix failure.
    auto short_output = cx::Buffer::with_size(3);
    {
        cx::io::SpanWriter short_writer(short_output.bytes());
        auto short_write = cx::io::write_text(short_writer, config->content);
        if (short_write || short_write.error().transferred != 3 ||
            short_write.error().reason != cx::io::TransferFailure::operation_error ||
            !short_write.error().progressKnown || !short_write.error().cause ||
            *short_write.error().cause != cx::io::MemoryStreamError::no_space) return 30;
    }
    auto scratch = cx::Buffer::with_size(3);
    auto writer = cx::fs::open_write(config->path, cx::fs::WriteMode::truncate);
    if (!writer) return 3;
    auto original_id = writer->identity();
    if (!original_id) return 20;
    auto alias_path = cx::Path::from_utf8(".cx/core-write-alias.bin");
    if (!alias_path) return 21;
    auto alias_reader = cx::fs::open_read(*alias_path);
    if (!alias_reader) return 22;
    auto alias_id = alias_reader->identity();
    if (!alias_id || !(*alias_id == *original_id)) return 23;
#ifdef _WIN32
    if (original_id->domain() != cx::fs::FileIdentityDomain::windows_file_id_128) return 24;
#else
    if (original_id->domain() != cx::fs::FileIdentityDomain::posix_dev_ino) return 24;
#endif
    auto other_path = cx::Path::from_utf8(".cx/core-write-other.bin");
    if (!other_path) return 25;
    auto other = cx::fs::open_write(*other_path, cx::fs::WriteMode::truncate);
    if (!other) return 26;
    auto other_id = other->identity();
    if (!other_id || *other_id == *original_id || !other->close()) return 27;
    auto written = cx::io::write_text(*writer, config->content);
    if (!written || *written != expected_size) return 4;
    if (!writer->flush() || !writer->close()) return 5;
    auto closed_identity = writer->identity();
    if (closed_identity || closed_identity.error().code().compare("cx.fs.closed") != 0) return 28;
    auto closed_write = writer->write_some({});
    if (closed_write || closed_write.error().code().compare("cx.fs.closed") != 0) return 6;

    // The alias was opened and queried before writing. Identity queries do not
    // consume its cursor; after the writer flushes/closes it reads all bytes.
    auto still_alias_id = alias_reader->identity();
    if (!still_alias_id || !(*still_alias_id == *original_id)) return 29;
    auto text = cx::io::read_text(*alias_reader, scratch.bytes());
    if (!text || !alias_reader->close() ||
        text->utf8().compare(config->content.utf8()) != 0 || text->code_points() != 5) return 8;

    auto second_reader = cx::fs::open_read(config->path);
    if (!second_reader) return 9;
    auto output = cx::Buffer::with_size(expected_size);
    {
        cx::io::SpanWriter sink(output.bytes());
        auto copied = cx::io::transfer(*second_reader, sink, scratch.bytes());
        if (!copied || copied->consumed != expected_size || copied->accepted != expected_size)
            return 10;
    }
    if (!second_reader->close()) return 11;
    const cx::Buffer& copied_bytes = output;
    auto copied_text = cx::Text::from_utf8(copied_bytes.bytes());
    if (!copied_text || copied_text->utf8().compare(config->content.utf8()) != 0) return 12;

    const auto schema = model::schema<Document>();
    const auto schema_json = model::schema_json<Document>();
    const auto& props = schema.at("properties");
    if (props.at("content").at("minLength").integer() != 5 ||
        props.at("path").at("x-cx-type").string().compare("cx.Path") != 0 ||
        !model::dump_json(*config) || schema_json.empty()) return 13;
    auto rejected = model::validate_json<Document>(
        R"({"content":"A\u0000小满🚀","path":"bad/\u0000PRIVATE_FILE"})");
    if (rejected || rejected.error().errors.size() != 1) return 14;
    const auto& issue = rejected.error().errors.at(0);
    const auto failure = rejected.error().as_value();
    if (issue.type.compare("cx.path.embedded_nul") != 0 || !issue.offset || *issue.offset != 4 ||
        failure.at("errors").at(0).at("loc").at(0).string().compare("path") != 0 ||
        rejected.error().json().find("PRIVATE_FILE") != schema_json.npos) return 15;
    return 0;
}
