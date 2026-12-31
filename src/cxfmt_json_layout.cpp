// SPDX-License-Identifier: Apache-2.0
#include "cxfmt_json_layout.hpp"

#include "cxfmt_owned_view.hpp"
#include <algorithm>
#include <string>
#include <string_view>
#include <utility>

namespace cx::fmt::detail {
namespace {

bool json_space(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

bool json_digit(char c) { return c >= '0' && c <= '9'; }
bool json_hex(char c) {
    return json_digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

class JsonLayout {
public:
    JsonLayout(std::string_view source, const Style& style, std::string_view newline)
        : source_(source), style_(style), newline_(own_format_bytes(newline)) {}

    Layout run() {
        // A pre-existing UTF-8 BOM is a document prefix, not a JSON token.
        // Parse after it, but preserve it in the first source gap.
        constexpr std::string_view utf8_bom = "\xef\xbb\xbf";
        const bool bom = source_.starts_with(utf8_bom);
        if (bom) at_ = utf8_bom.size();
        skip_space();
        if (at_ == source_.size()) {
            fail("expected a JSON value", at_, at_);
        } else if (value(0)) {
            skip_space();
            if (at_ != source_.size()) fail("unexpected content after JSON value", at_, at_ + 1);
        }
        auto& tokens = output_.document.tokens;
        output_.gaps.resize(tokens.size() + 1);
        if (!output_.document.diagnostics.empty()) {
            std::size_t end = 0;
            for (std::size_t i = 0; i < tokens.size(); ++i) {
                output_.gaps[i] = own_format_bytes(source_.substr(end, tokens[i].begin - end));
                end = tokens[i].end;
            }
            output_.gaps.back() = own_format_bytes(source_.substr(end));
            return std::move(output_);
        }
        if (tokens.empty()) return std::move(output_);
        if (bom) output_.gaps[0] = own_format_bytes(utf8_bom);
        unsigned depth = 0;
        for (std::size_t i = 0; i < tokens.size(); ++i) {
            const auto text = tokens[i].text;
            const bool close = text == "}" || text == "]";
            if (close && depth) --depth;
            if (i) {
                const auto prev = tokens[i - 1].text;
                const bool empty = (prev == "{" && text == "}") ||
                                   (prev == "[" && text == "]");
                if (empty || text == "," || text == ":") {
                    output_.gaps[i].clear();
                } else if (prev == "{ " || prev == "{" || prev == "[" || prev == "," || close) {
                    output_.gaps[i] = newline_ + indentation(style_, depth);
                } else if (prev == ":") {
                    output_.gaps[i] = " ";
                }
            }
            if (text == "{" || text == "[") ++depth;
        }
        if (style_.final_newline) output_.gaps.back() = newline_;
        return std::move(output_);
    }

private:
    std::string_view source_;
    const Style& style_;
    std::string newline_;
    std::size_t at_ = 0;
    Layout output_;

    void skip_space() {
        while (at_ < source_.size() && json_space(source_[at_])) ++at_;
    }

    bool fail(std::string message, std::size_t begin, std::size_t end) {
        if (output_.document.diagnostics.empty())
            output_.document.diagnostics.push_back(diagnostic(source_, "json.syntax", std::move(message), begin, end));
        return false;
    }

    bool expected(std::string message) {
        return fail(std::move(message), at_, std::min(at_ + 1, source_.size()));
    }

    void token(Kind kind, std::size_t begin) {
        output_.document.tokens.push_back({kind, begin, at_, source_.substr(begin, at_ - begin), false});
    }

    bool punctuation(char c) {
        if (at_ == source_.size() || source_[at_] != c) return false;
        const auto begin = at_++;
        token(Kind::punctuation, begin);
        return true;
    }

    bool utf8() {
        const auto begin = at_;
        const auto lead = static_cast<unsigned char>(source_[at_++]);
        unsigned count = 0;
        unsigned char low = 0x80, high = 0xbf;
        if (lead >= 0xc2 && lead <= 0xdf) count = 1;
        else if (lead >= 0xe0 && lead <= 0xef) {
            count = 2;
            if (lead == 0xe0) low = 0xa0;
            if (lead == 0xed) high = 0x9f;
        } else if (lead >= 0xf0 && lead <= 0xf4) {
            count = 3;
            if (lead == 0xf0) low = 0x90;
            if (lead == 0xf4) high = 0x8f;
        } else return fail("invalid UTF-8 in JSON string", begin, at_);
        for (unsigned i = 0; i < count; ++i) {
            if (at_ == source_.size()) return fail("incomplete UTF-8 in JSON string", begin, at_);
            const auto c = static_cast<unsigned char>(source_[at_]);
            if (c < low || c > high) return fail("invalid UTF-8 in JSON string", begin, at_ + 1);
            ++at_;
            low = 0x80;
            high = 0xbf;
        }
        return true;
    }

    bool string() {
        const auto begin = at_++;
        while (at_ < source_.size()) {
            const auto c = static_cast<unsigned char>(source_[at_]);
            if (c == '"') {
                ++at_;
                token(Kind::literal, begin);
                return true;
            }
            if (c < 0x20) return fail("unescaped control character in JSON string", at_, at_ + 1);
            if (c >= 0x80) {
                if (!utf8()) return false;
                continue;
            }
            ++at_;
            if (c != '\\') continue;
            if (at_ == source_.size()) return fail("unterminated JSON escape", at_ - 1, at_);
            const char escape = source_[at_++];
            if (escape == 'u') {
                for (unsigned i = 0; i < 4; ++i) {
                    if (at_ == source_.size() || !json_hex(source_[at_]))
                        return expected("expected four hexadecimal digits after \\u");
                    ++at_;
                }
            } else if (std::string_view("\"\\/bfnrt").find(escape) == std::string_view::npos) {
                return fail("invalid JSON escape", at_ - 1, at_);
            }
        }
        return fail("unterminated JSON string", begin, at_);
    }

    bool number() {
        const auto begin = at_;
        if (source_[at_] == '-') ++at_;
        if (at_ == source_.size() || !json_digit(source_[at_])) return expected("expected digit in JSON number");
        if (source_[at_] == '0') {
            ++at_;
            if (at_ < source_.size() && json_digit(source_[at_])) return expected("leading zero in JSON number");
        } else {
            while (at_ < source_.size() && json_digit(source_[at_])) ++at_;
        }
        if (at_ < source_.size() && source_[at_] == '.') {
            ++at_;
            if (at_ == source_.size() || !json_digit(source_[at_])) return expected("expected digit after decimal point");
            while (at_ < source_.size() && json_digit(source_[at_])) ++at_;
        }
        if (at_ < source_.size() && (source_[at_] == 'e' || source_[at_] == 'E')) {
            ++at_;
            if (at_ < source_.size() && (source_[at_] == '+' || source_[at_] == '-')) ++at_;
            if (at_ == source_.size() || !json_digit(source_[at_])) return expected("expected digit in JSON exponent");
            while (at_ < source_.size() && json_digit(source_[at_])) ++at_;
        }
        token(Kind::number, begin);
        return true;
    }

    bool keyword(std::string_view word) {
        const auto begin = at_;
        for (char c : word) {
            if (at_ == source_.size() || source_[at_] != c) return expected("invalid JSON literal");
            ++at_;
        }
        token(Kind::word, begin);
        return true;
    }

    bool container(unsigned depth, bool object) {
        const char close = object ? '}' : ']';
        punctuation(object ? '{' : '[');
        skip_space();
        if (punctuation(close)) return true;
        for (;;) {
            if (object) {
                if (at_ == source_.size() || source_[at_] != '"') return expected("expected a JSON object key");
                if (!string()) return false;
                skip_space();
                if (!punctuation(':')) return expected("expected ':' after JSON object key");
                skip_space();
            }
            if (!value(depth + 1)) return false;
            skip_space();
            if (punctuation(close)) return true;
            if (!punctuation(',')) return expected(object ? "expected ',' or '}'" : "expected ',' or ']'");
            skip_space();
        }
    }

    bool value(unsigned depth) {
        if (depth > 256) return expected("JSON nesting limit exceeded");
        if (at_ == source_.size()) return expected("expected a JSON value");
        const char c = source_[at_];
        if (c == '{' || c == '[') return container(depth, c == '{');
        if (c == '"') return string();
        if (c == '-' || json_digit(c)) return number();
        if (c == 't') return keyword("true");
        if (c == 'f') return keyword("false");
        if (c == 'n') return keyword("null");
        return expected("expected a JSON value");
    }
};

} // namespace

Layout layout_json(std::string_view source, const Style& style, std::string_view newline) {
    const std::string_view nl = style.newline == Newline::lf ? std::string_view("\n") :
                                style.newline == Newline::crlf ? std::string_view("\r\n") :
                                newline.empty() ? (source.find("\r\n") != std::string_view::npos ? std::string_view("\r\n") : std::string_view("\n")) : newline;
    return JsonLayout(source, style, nl).run();
}

} // namespace cx::fmt::detail
