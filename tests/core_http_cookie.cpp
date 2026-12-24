// SPDX-License-Identifier: Apache-2.0
#include "cx/http/cookie.hpp"

#include <string>

int main() {
    using namespace cx::http;

    Cookies cookies;
    if (!cookies.parse("id=one; theme=dark; id=two; empty=")) return 1;
    if (cookies.size() != 4) return 2;
    if (cookies.first("id") != std::optional<std::string_view>("one")) return 3;
    const auto ids = cookies.all("id");
    if (ids.size() != 2 || ids[0] != "one" || ids[1] != "two") return 4;
    if (cookies.first("empty") != std::optional<std::string_view>("")) return 5;
    if (!cookies.parse(" spaced = value ") || cookies.first("spaced") != std::nullopt) return 6;

    SetCookie outgoing{"sid", "abc_123"};
    outgoing.path = "/app";
    outgoing.domain = "example.test";
    outgoing.maxAge = 60;
    outgoing.secure = true;
    outgoing.httpOnly = true;
    outgoing.sameSite = SameSite::lax;
    auto serialized = serialize(outgoing);
    if (!serialized || serialized.value() !=
        "sid=abc_123; Path=/app; Domain=example.test; Max-Age=60; Secure; HttpOnly; SameSite=Lax") return 7;

    outgoing.sameSite = SameSite::strict;
    if (serialize(outgoing).value().find("SameSite=Strict") == std::string::npos) return 8;
    outgoing.sameSite = SameSite::none;
    if (serialize(outgoing).value().find("SameSite=None") == std::string::npos) return 9;

    if (serialize(SetCookie{"bad name", "x"})) return 10;
    if (serialize(SetCookie{"ok", "bad value"})) return 11;
    SetCookie crlf{"ok", "x"};
    crlf.path = "/\r\nInjected: yes";
    if (serialize(crlf)) return 12;

    Cookies limited(CookieOptions{1, 8});
    if (!limited.parse("a=1")) return 13;
    if (limited.parse("b=2")) return 14;
    Cookies too_big(CookieOptions{2, 3});
    if (too_big.parse("name=value")) return 15;
    Cookies malformed;
    if (malformed.parse("ok=1; broken")) return 16;
    if (malformed.parse("bad;name=x")) return 17;
    if (malformed.parse("x=bad value")) return 18;
    return 0;
}
