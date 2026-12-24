// SPDX-License-Identifier: Apache-2.0

#include "cx/http/content_disposition.hpp"

#include <cassert>
#include <string>
#include <string_view>

using cx::http::ContentDisposition;
using cx::http::Headers;
using cx::http::MediaErrorCode;
using cx::http::format_content_disposition;
using cx::http::make_content_disposition;
using cx::http::parse_content_disposition_header;
using cx::http::set_content_disposition_header;

int main() {
    {
        auto parsed = ContentDisposition::parse("attachment; filename=\"report; final.txt\"");
        assert(parsed);
        assert(parsed->is_attachment());
        assert(parsed->filename() == std::string_view("report; final.txt"));
    }

    {
        constexpr std::string_view filename = "résumé; final.txt";
        auto formatted = format_content_disposition(true, filename);
        assert(formatted);
        assert(formatted->find("attachment") == 0);
        assert(formatted->find("filename=") != std::string::npos);
        assert(formatted->find("filename*=UTF-8''") != std::string::npos);

        auto parsed = ContentDisposition::parse(*formatted);
        assert(parsed);
        assert(parsed->is_attachment());
        assert(parsed->filename() == filename);
    }

    {
        auto formatted = format_content_disposition(false, "view;source.html");
        assert(formatted);
        auto parsed = ContentDisposition::parse(*formatted);
        assert(parsed);
        assert(parsed->is_inline());
        assert(parsed->filename() == std::string_view("view;source.html"));
    }

    {
        Headers headers;
        auto disposition = make_content_disposition(true, "資料; 2026.txt");
        assert(disposition);
        assert(set_content_disposition_header(headers, *disposition));
        auto parsed = parse_content_disposition_header(headers);
        assert(parsed);
        assert(parsed->filename() == std::string_view("資料; 2026.txt"));
    }

    {
        Headers headers;
        auto missing = parse_content_disposition_header(headers);
        assert(!missing);
        assert(missing.error().code == MediaErrorCode::empty_input);
    }

    return 0;
}
