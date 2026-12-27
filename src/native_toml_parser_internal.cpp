// SPDX-License-Identifier: Apache-2.0
#include "native_toml_parser_internal.hpp"
#include <utility>

namespace cx::toml_native {
bool Reader::fail(ParseError code,SourcePoint point) {
    if (diagnostic.code==ParseError::none) {
        diagnostic.code=code;
        diagnostic.point=point;
    }
    return false;
}
bool Reader::fail(TreeIssue issue) {
    if (diagnostic.code==ParseError::none) {
        diagnostic.code=issue.code;
        diagnostic.point=issue.point;
        diagnostic.has_related=issue.has_related;
        diagnostic.related=issue.related;
    }
    return false;
}
bool Reader::advance(LexMode mode) {
    if (diagnostic.code!=ParseError::none) return false;
    if (lexer_.next(mode,token)) return true;
    diagnostic.code=ParseError::lexical;
    diagnostic.point=token.error_point;
    diagnostic.lexical=token.error;
    return false;
}
bool Reader::skip_horizontal(LexMode mode) {
    while (token.kind==LexKind::horizontal)
        if (!advance(mode)) return false;
    return true;
}
std::string_view Reader::raw() const {
    return source_.substr(token.span.begin.byte,token.span.end.byte-token.span.begin.byte);
}
bool Reader::scalar_failure(ScalarResult scalar) {
    const auto begin=token.span.begin.byte;
    const auto size=token.span.end.byte-begin;
    const auto offset=scalar.errorOffset<=size?scalar.errorOffset:size;
    const auto target=begin+offset;
    // Failure-only exact source mapping using the already verified cursor;
    // no second UTF-8 decoder and no rescanning on successful scalar tokens.
    SourceCursor scan(source_);
    auto point=token.span.begin;
    while (scan.point().byte<target) {
        const auto unit=scan.consume();
        if (unit.status!=SourceStatus::scalar && unit.status!=SourceStatus::newline) break;
        if (unit.span.end.byte>target) {
            point=unit.span.begin;
            point.byte=target;
            break;
        }
        point=unit.span.end;
    }
    if (scan.point().byte==target) point=scan.point();
    if (diagnostic.code==ParseError::none) {
        diagnostic.code=scalar.status==ScalarStatus::unsupported ? ParseError::unsupported_scalar : ParseError::invalid_scalar;
        diagnostic.scalar=scalar.status;
        diagnostic.point=point;
    }
    return false;
}
bool parse_key_path(Reader& reader,std::vector<KeyPart>& path) {
    path.clear();
    for (;;) {
        if (reader.token.kind!=LexKind::bare_key && reader.token.kind!=LexKind::string)
            return reader.fail(ParseError::expected_key,reader.token.span.begin);
        if (path.size()>=reader.limits.max_depth)
            return reader.fail(ParseError::resource_limit,reader.token.span.begin);
        KeyPart part;
        part.span=reader.token.span;
        part.text=std::move(reader.token.decoded);
        path.push_back(std::move(part));
        if (!reader.advance(LexMode::key) || !reader.skip_horizontal(LexMode::key)) return false;
        if (reader.token.kind!=LexKind::dot) return true;
        if (!reader.advance(LexMode::key) || !reader.skip_horizontal(LexMode::key)) return false;
    }
}
} // namespace cx::toml_native
