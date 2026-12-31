// SPDX-License-Identifier: Apache-2.0
#include "native_toml_lexer.hpp"

namespace cx::toml_native {
namespace {
bool scalar(SourceUnit u, std::uint32_t c) noexcept {
    return u.status == SourceStatus::scalar && u.scalar == c;
}
bool horizontal(SourceUnit u) noexcept {
    return scalar(u,' ') || scalar(u,'\t');
}
bool source_error(SourceUnit u) noexcept {
    return u.status == SourceStatus::invalid_utf8 || u.status == SourceStatus::lone_cr ||
           u.status == SourceStatus::coordinate_overflow;
}
bool raw_control(std::uint32_t c) noexcept { return (c < 0x20 && c != '\t') || c == 0x7f; }
bool digit(std::uint32_t c) noexcept { return c >= '0' && c <= '9'; }
bool bare(std::uint32_t c) noexcept {
    return digit(c) || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c == '-';
}
int hex(std::uint32_t c) noexcept {
    if (digit(c)) return static_cast<int>(c-'0');
    if (c >= 'a' && c <= 'f') return static_cast<int>(c-'a')+10;
    if (c >= 'A' && c <= 'F') return static_cast<int>(c-'A')+10;
    return -1;
}
bool atom_end(SourceUnit u) noexcept {
    return u.status == SourceStatus::end || u.status == SourceStatus::newline ||
           horizontal(u) || scalar(u,'#') || scalar(u,',') ||
           scalar(u,'[') || scalar(u,']') || scalar(u,'{') || scalar(u,'}') ||
           scalar(u,'=') || scalar(u,'"') || scalar(u,'\'');
}
} // namespace

bool Lexer::fail(LexToken& token, LexError error, SourcePoint point) {
    failure_ = error;
    failure_point_ = point;
    token.kind = LexKind::error;
    token.error = error;
    token.error_point = point;
    token.span.end = point;
    token.decoded.clear();
    return false;
}
bool Lexer::source_fail(LexToken& token, SourceUnit unit) {
    auto code = LexError::invalid_utf8;
    if (unit.status == SourceStatus::lone_cr) code = LexError::lone_cr;
    else if (unit.status == SourceStatus::coordinate_overflow) code = LexError::coordinate_overflow;
    return fail(token,code,unit.span.begin);
}
bool Lexer::finish(LexToken& token, LexKind kind) {
    token.kind = kind;
    token.span.end = cursor_.point();
    return true;
}
void Lexer::append_raw(LexToken& token, SourceUnit unit) {
    token.decoded.append(source_.data()+unit.span.begin.byte,unit.span.end.byte-unit.span.begin.byte);
}
void Lexer::append_scalar(LexToken& token, std::uint32_t code) {
    char bytes[4];
    std::size_t size=0;
    if (code <= 0x7f) bytes[size++]=static_cast<char>(code);
    else if (code <= 0x7ff) {
        bytes[size++]=static_cast<char>(0xc0 | (code>>6));
        bytes[size++]=static_cast<char>(0x80 | (code&0x3f));
    } else if (code <= 0xffff) {
        bytes[size++]=static_cast<char>(0xe0 | (code>>12));
        bytes[size++]=static_cast<char>(0x80 | ((code>>6)&0x3f));
        bytes[size++]=static_cast<char>(0x80 | (code&0x3f));
    } else {
        bytes[size++]=static_cast<char>(0xf0 | (code>>18));
        bytes[size++]=static_cast<char>(0x80 | ((code>>12)&0x3f));
        bytes[size++]=static_cast<char>(0x80 | ((code>>6)&0x3f));
        bytes[size++]=static_cast<char>(0x80 | (code&0x3f));
    }
    token.decoded.append(bytes,size);
}
bool Lexer::escape(LexToken& token, bool multiline) {
    auto u=cursor_.peek();
    if (source_error(u)) return source_fail(token,u);
    if (multiline && (horizontal(u) || u.status==SourceStatus::newline)) {
        while (horizontal(u)) { cursor_.consume(); u=cursor_.peek(); }
        if (source_error(u)) return source_fail(token,u);
        if (u.status!=SourceStatus::newline) return fail(token,LexError::invalid_escape,u.span.begin);
        do { cursor_.consume(); u=cursor_.peek(); }
        while (horizontal(u) || u.status==SourceStatus::newline);
        if (source_error(u)) return source_fail(token,u);
        return true;
    }
    if (u.status!=SourceStatus::scalar) return fail(token,LexError::invalid_escape,u.span.begin);
    const auto code=u.scalar;
    cursor_.consume();
    if (code=='b') token.decoded.push_back('\b');
    else if (code=='t') token.decoded.push_back('\t');
    else if (code=='n') token.decoded.push_back('\n');
    else if (code=='f') token.decoded.push_back('\f');
    else if (code=='r') token.decoded.push_back('\r');
    else if (code=='"' || code=='\\') token.decoded.push_back(static_cast<char>(code));
    else if (code=='u' || code=='U') {
        std::uint32_t cp=0;
        const unsigned digits=code=='u' ? 4u : 8u;
        for (unsigned i=0;i<digits;++i) {
            const auto v=cursor_.peek();
            if (source_error(v)) return source_fail(token,v);
            const auto nibble=v.status==SourceStatus::scalar ? hex(v.scalar) : -1;
            if (nibble<0) return fail(token,LexError::invalid_unicode_escape,v.span.begin);
            cp=(cp<<4)|static_cast<std::uint32_t>(nibble);
            cursor_.consume();
        }
        if (cp>0x10ffff || (cp>=0xd800 && cp<=0xdfff))
            return fail(token,LexError::invalid_unicode_escape,u.span.begin);
        append_scalar(token,cp);
    } else return fail(token,LexError::invalid_escape,u.span.begin);
    return true;
}
bool Lexer::quoted(LexMode mode, LexToken& token, std::uint32_t quote) {
    cursor_.consume(); // opening quote
    bool multiline=false;
    if (scalar(cursor_.peek(),quote)) {
        cursor_.consume();
        if (!scalar(cursor_.peek(),quote)) return finish(token,LexKind::string); // empty
        if (mode==LexMode::key) return fail(token,LexError::multiline_key,cursor_.point());
        cursor_.consume();
        multiline=true;
        if (cursor_.peek().status==SourceStatus::newline) cursor_.consume();
    }
    for (;;) {
        const auto u=cursor_.peek();
        if (source_error(u)) return source_fail(token,u);
        if (u.status==SourceStatus::end) return fail(token,LexError::unterminated_string,u.span.begin);
        if (u.status==SourceStatus::newline) {
            if (!multiline) return fail(token,LexError::newline_in_string,u.span.begin);
            cursor_.consume();
            token.decoded.push_back('\n');
            continue;
        }
        if (scalar(u,quote)) {
            cursor_.consume();
            if (!multiline) return finish(token,LexKind::string);
            unsigned count=1;
            while (scalar(cursor_.peek(),quote)) {
                if (count==5) return fail(token,LexError::quote_run,cursor_.point());
                cursor_.consume();
                ++count;
            }
            const auto content=count>=3 ? count-3 : count;
            for (unsigned i=0;i<content;++i) token.decoded.push_back(static_cast<char>(quote));
            if (count>=3) return finish(token,LexKind::string);
            continue;
        }
        if (raw_control(u.scalar)) return fail(token,LexError::raw_control,u.span.begin);
        cursor_.consume();
        if (quote=='"' && u.scalar=='\\') {
            if (!escape(token,multiline)) return false;
        } else append_raw(token,u);
    }
}
bool Lexer::date_space(SourcePoint begin, SourcePoint at) const noexcept {
    // Only a complete date prefix followed by one space and the HH: start
    // can include that space in the raw scalar; lane5 validates all fields.
    if (at.byte-begin.byte!=10 || source_.size()-at.byte<4 || source_[at.byte]!=' ')
        return false;
    for (std::size_t i=0;i<10;++i) {
        const auto c=static_cast<unsigned char>(source_[begin.byte+i]);
        if (i==4 || i==7) { if (c!='-') return false; }
        else if (!digit(c)) return false;
    }
    return digit(static_cast<unsigned char>(source_[at.byte+1])) &&
           digit(static_cast<unsigned char>(source_[at.byte+2])) && source_[at.byte+3]==':';
}
bool Lexer::next(LexMode mode, LexToken& token) {
    token.decoded.clear();
    token.error=LexError::none;
    token.span.begin=cursor_.point();
    token.span.end=token.span.begin;
    token.error_point=token.span.begin;
    if (failure_!=LexError::none) {
        token.span.begin=failure_point_;
        return fail(token,failure_,failure_point_);
    }
    auto u=cursor_.peek();
    if (source_error(u)) return source_fail(token,u);
    if (u.status==SourceStatus::end) return finish(token,LexKind::end);
    if (u.status==SourceStatus::newline) { cursor_.consume(); return finish(token,LexKind::newline); }
    if (horizontal(u)) {
        do { cursor_.consume(); u=cursor_.peek(); } while (horizontal(u));
        return finish(token,LexKind::horizontal);
    }
    if (scalar(u,'#')) {
        cursor_.consume();
        for (;;) {
            u=cursor_.peek();
            if (source_error(u)) return source_fail(token,u);
            if (u.status==SourceStatus::end || u.status==SourceStatus::newline) break;
            if (raw_control(u.scalar)) return fail(token,LexError::raw_control,u.span.begin);
            cursor_.consume();
        }
        return finish(token,LexKind::comment);
    }
    if (scalar(u,'"') || scalar(u,'\'')) return quoted(mode,token,u.scalar);
    if (raw_control(u.scalar)) return fail(token,LexError::raw_control,u.span.begin);
    LexKind punctuation=LexKind::error;
    if (u.scalar=='=') punctuation=LexKind::equal;
    else if (u.scalar=='.' && mode==LexMode::key) punctuation=LexKind::dot;
    else if (u.scalar==',') punctuation=LexKind::comma;
    else if (u.scalar=='[') punctuation=LexKind::square_open;
    else if (u.scalar==']') punctuation=LexKind::square_close;
    else if (u.scalar=='{') punctuation=LexKind::brace_open;
    else if (u.scalar=='}') punctuation=LexKind::brace_close;
    if (punctuation!=LexKind::error) { cursor_.consume(); return finish(token,punctuation); }
    if (mode==LexMode::key) {
        if (!bare(u.scalar)) return fail(token,LexError::invalid_key,u.span.begin);
        do { cursor_.consume(); u=cursor_.peek(); } while (u.status==SourceStatus::scalar && bare(u.scalar));
        token.decoded.append(source_.data()+token.span.begin.byte,cursor_.point().byte-token.span.begin.byte);
        return finish(token,LexKind::bare_key);
    }
    // Scalar spelling only, not numeric/date validity or document grammar.
    for (;;) {
        u=cursor_.peek();
        if (source_error(u)) return source_fail(token,u);
        if (scalar(u,' ') && date_space(token.span.begin,u.span.begin)) {
            cursor_.consume();
            continue;
        }
        if (atom_end(u)) break;
        if (raw_control(u.scalar)) return fail(token,LexError::raw_control,u.span.begin);
        cursor_.consume();
    }
    return finish(token,LexKind::scalar);
}
} // namespace cx::toml_native
