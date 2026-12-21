// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
#include <charconv>
#include <cctype>
#include <string_view>

// Chocolatey v2 publishes Atom/OData, and offline feeds may supply nuspec.
// This reader accepts only a small, non-expanding XML subset. No DTDs,
// user-defined entities, stylesheet processing or external resources.
namespace cx::winfeed {
struct Element {
    string name, content;
    std::map<string, string> attributes;
    std::vector<Element> children;
    string attr(const string &key) const {
        auto it = attributes.find(key);
        return it == attributes.end() ? string{} : it->second;
    }
    const Element &child(const string &key) const {
        static const Element none{};
        for (const auto &item : children)
            if (item.name == key)
                return item;
        return none;
    }
    string value(const string &key) const { return trim(child(key).content); }
};

class ChocoXml {
    std::string_view input;
    size_t remaining = 100000;
    [[noreturn]] static void invalid() { fail("catalog", "invalid or unsupported Chocolatey XML"); }
    bool take(std::string_view s) {
        if (!input.starts_with(s))
            return false;
        input.remove_prefix(s.size());
        return true;
    }
    void space() {
        while (!input.empty() && std::isspace(static_cast<unsigned char>(input.front())))
            input.remove_prefix(1);
    }
    std::string_view until(std::string_view stop) {
        auto len = input.find(stop);
        if (len == input.npos)
            invalid();
        auto value = input.substr(0, len);
        input.remove_prefix(len + stop.size());
        return value;
    }
    std::string_view name() {
        auto at = input.find_first_not_of(
            "_:ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789.-");
        if (!at || at > 256)
            invalid();
        auto token = input.substr(0, at);
        input.remove_prefix(at);
        return token;
    }
    static void entity(string &value, std::string_view key) {
        if (key == "amp")
            value += '&';
        else if (key == "quot")
            value += '"';
        else if (key == "apos")
            value += '\'';
        else if (key == "lt")
            value += '<';
        else if (key == "gt")
            value += '>';
        else if (key.starts_with('#')) {
            int base = key.starts_with("#x") ? 16 : 10;
            key.remove_prefix(base == 16 ? 2 : 1);
            unsigned code = 0;
            auto end = key.data() + key.size();
            auto [ptr, ec] = std::from_chars(key.data(), end, code, base);
            if (ptr != end || ec != std::errc{} || code > 0x10ffff ||
                (code >= 0xd800 && code <= 0xdfff) || code == 0xfffe || code == 0xffff ||
                (code < 32 && code != 9 && code != 10 && code != 13))
                invalid();
            if (code < 0x80) {
                value += char(code);
            } else {
                int extra = code < 0x800 ? 1 : code < 0x10000 ? 2 : 3;
                value += char((extra == 1   ? 0xc0
                               : extra == 2 ? 0xe0
                                            : 0xf0) |
                              (code >> (6 * extra)));
                while (extra--)
                    value += char(0x80 | (63 & (code >> (6 * extra))));
            }
        } else {
            invalid();
        }
    }
    static string decode(std::string_view src) {
        string out;
        while (!src.empty()) {
            auto at = src.find('&');
            out += src.substr(0, at);
            if (at == src.npos)
                break;
            src.remove_prefix(at + 1);
            auto last = src.find(';');
            if (last > 16)
                invalid();
            entity(out, src.substr(0, last));
            src.remove_prefix(last + 1);
        }
        return out;
    }
    void comments() {
        space();
        while (take("<!--")) {
            until("-->");
            space();
        }
    }
    Element parse(unsigned depth) {
        if (!take("<") || depth > 40 || !remaining--)
            invalid();
        auto tag = name();
        Element result{};
        result.name = string(tag.substr(tag.rfind(':') + 1));
        for (;;) {
            space();
            if (take("/>"))
                return result;
            if (take(">"))
                break;
            if (result.attributes.size() >= 64)
                invalid();
            auto key = name();
            space();
            if (!take("="))
                invalid();
            space();
            auto quote = input.substr(0, 1);
            if (!take("'") && !take("\""))
                invalid();
            auto val = until(quote);
            if (val.contains('<') || !result.attributes.emplace(string(key), decode(val)).second)
                invalid();
        }
        for (;;) {
            if (take("</")) {
                if (name() != tag)
                    invalid();
                space();
                if (!take(">"))
                    invalid();
                return result;
            }
            if (take("<![CDATA[")) {
                result.content += until("]]>");
            } else if (take("<!--")) {
                until("-->");
            } else if (input.starts_with('<')) {
                result.children.emplace_back(parse(depth + 1));
            } else {
                auto n = input.find('<');
                if (n == input.npos)
                    invalid();
                result.content += decode(input.substr(0, n));
                input.remove_prefix(n);
            }
        }
    }

  public:
    explicit ChocoXml(std::string_view doc) : input(doc) {}
    Element read() {
        if (input.contains('\0'))
            invalid();
        take("\xef\xbb\xbf");
        space();
        if (take("<?xml "))
            until("?>");
        comments();
        auto root = parse(0);
        comments();
        if (!input.empty())
            invalid();
        return root;
    }
};
} // namespace cx::winfeed
