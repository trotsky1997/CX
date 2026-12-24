// SPDX-License-Identifier: Apache-2.0

#include "cx/http/media.hpp"

#include <cassert>
#include <string>
#include <string_view>

namespace cx::http::tests {

void test_core_http_media() {
    {
        auto parsed = MediaType::parse(" Text/Plain; CHARSET=utf-8; note=\"a; \\\"quote\\\"\\\\tail\"");
        assert(parsed);
        assert(parsed->type() == "text");
        assert(parsed->subtype() == "plain");
        assert(parsed->essence() == "text/plain");
        assert(parsed->is("TEXT", "PLAIN"));
        assert(parsed->charset() == std::optional<std::string_view>{"utf-8"});
        assert(parsed->parameter("NOTE") == std::optional<std::string_view>{"a; \"quote\"\\tail"});
        auto serialized = parsed->serialize();
        assert(serialized);
        assert(*serialized == "text/plain; charset=utf-8; note=\"a; \\\"quote\\\"\\\\tail\"");
    }

    {
        auto parsed = MediaType::parse("application/problem+json");
        assert(parsed);
        assert(parsed->structured_syntax_suffix() == std::optional<std::string_view>{"json"});
        assert(!parsed->parameter("charset"));
    }

    {
        MediaParseOptions options;
        options.duplicate_policy = DuplicateParameterPolicy::preserve_all;
        auto parsed = MediaType::parse("text/plain; x=one; X=two", options);
        assert(parsed);
        assert(parsed->parameter("x") == std::optional<std::string_view>{"one"});
        const auto values = parsed->parameters("X");
        assert(values.size() == 2);
        assert(values[0] == "one" && values[1] == "two");
        assert(parsed->erase_parameter("x") == 2);
        assert(parsed->parameters().empty());

        auto duplicate = MediaType::parse("text/plain; a=1; A=2");
        assert(!duplicate);
        assert(duplicate.error().code == MediaErrorCode::duplicate_parameter);

        options.duplicate_policy = DuplicateParameterPolicy::keep_last;
        auto last = MediaType::parse("text/plain; a=1; A=2", options);
        assert(last && last->parameter("a") == std::optional<std::string_view>{"2"});
    }

    {
        assert(!MediaType::parse(""));
        assert(!MediaType::parse("text/"));
        assert(!MediaType::parse("text plain"));
        auto truncated = MediaType::parse("text/plain; name=\"unfinished");
        assert(!truncated);
        assert(truncated.error().code == MediaErrorCode::unterminated_quoted_string);
        assert(!MediaType::parse("text/plain; bad name=value"));

        MediaParseOptions byte_limit;
        byte_limit.max_bytes = 8;
        auto oversized = MediaType::parse("text/plain", byte_limit);
        assert(!oversized && oversized.error().code == MediaErrorCode::too_many_bytes);

        MediaParseOptions param_limit;
        param_limit.max_params = 1;
        auto too_many = MediaType::parse("text/plain; a=1; b=2", param_limit);
        assert(!too_many && too_many.error().code == MediaErrorCode::too_many_params);
    }

    {
        MediaType media;
        assert(media.set_type("Application"));
        assert(media.set_subtype("JSON"));
        assert(media.add_parameter("charset", "utf-8"));
        assert(!media.add_parameter("CHARSET", "ascii"));
        assert(media.set_parameter("CHARSET", "ascii"));
        assert(media.charset() == std::optional<std::string_view>{"ascii"});
        MediaFormatOptions format;
        format.always_quote_values = true;
        auto serialized = media.serialize(format);
        assert(serialized && *serialized == "application/json; charset=\"ascii\"");
    }

    {
        auto disposition = ContentDisposition::parse(
            "Attachment; filename=\"report \\\"final\\\".txt\"; filename*=utf-8'en'%E2%82%AC.txt");
        assert(disposition);
        assert(disposition->is_attachment());
        assert(disposition->is("ATTACHMENT"));
        assert(disposition->ascii_filename() == std::optional<std::string_view>{"report \"final\".txt"});
        assert(disposition->ext_filename() == std::optional<std::string_view>{"\xE2\x82\xAC.txt"});
        assert(disposition->filename() == disposition->ext_filename());
        assert(disposition->ext_filename_language() == std::optional<std::string_view>{"en"});
        auto serialized = disposition->serialize();
        assert(serialized);
        assert(*serialized == "attachment; filename=\"report \\\"final\\\".txt\"; filename*=utf-8'en'%E2%82%AC.txt");

        auto bad_percent = ContentDisposition::parse("attachment; filename*=utf-8''bad%Q0");
        assert(!bad_percent && bad_percent.error().code == MediaErrorCode::invalid_percent_encoding);
    }

    {
        ContentDisposition disposition;
        assert(disposition.set_disposition_type("Form-Data"));
        assert(disposition.is_form_data());
        assert(disposition.set_filename("plain.txt"));
        assert(disposition.set_ext_filename("caf\xC3\xA9.txt", "fr"));
        assert(disposition.filename() == std::optional<std::string_view>{"caf\xC3\xA9.txt"});
        auto encoded = disposition.serialize();
        assert(encoded && encoded->find("filename*=utf-8'fr'caf%C3%A9.txt") != std::string::npos);

        ContentDispositionOptions no_ext;
        no_ext.decode_filename_star = false;
        auto rejected = ContentDisposition::parse("attachment; filename*=utf-8''x", no_ext);
        assert(!rejected && rejected.error().code == MediaErrorCode::unsupported_ext_param);
    }
}

} // namespace cx::http::tests

int main() { cx::http::tests::test_core_http_media(); return 0; }
