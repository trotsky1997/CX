// SPDX-License-Identifier: Apache-2.0

#include "cx/http/cookie_jar.hpp"

#include <cassert>
#include <string>

using namespace cx::http;

namespace {

Url url(std::string_view text) {
    auto parsed = Url::parse(text);
    assert(parsed.has_value());
    return std::move(parsed).value();
}

SetCookie cookie(std::string name, std::string value) {
    SetCookie result;
    result.name = std::move(name);
    result.value = std::move(value);
    return result;
}

} // namespace

int main() {
    CookieJar jar;
    const auto origin = url("https://shop.example.test/account/login");

    auto session = cookie("session", "abc");
    assert(jar.store(origin, session, 100).has_value());

    auto scoped = cookie("cart", "two");
    scoped.path = "/account";
    scoped.domain = ".example.test";
    scoped.secure = true;
    scoped.maxAge = 60;
    assert(jar.store(origin, scoped, 100).has_value());

    auto matched = jar.cookie_header(url("https://shop.example.test/account/items"), 120);
    assert(matched.has_value());
    assert(matched.value() == "cart=two; session=abc");

    auto sibling = jar.cookie_header(url("https://cdn.example.test/account/items"), 120);
    assert(sibling.has_value());
    assert(sibling.value() == "cart=two");

    auto insecure = jar.cookie_header(url("http://shop.example.test/account/items"), 120);
    assert(insecure.has_value());
    assert(insecure.value() == "session=abc");

    auto outside_path = jar.cookie_header(url("https://shop.example.test/accounting"), 120);
    assert(outside_path.has_value());
    assert(outside_path.value() == "session=abc");

    auto expired = jar.cookie_header(url("https://shop.example.test/account/items"), 160);
    assert(expired.has_value());
    assert(expired.value() == "session=abc");

    auto removal = cookie("session", "ignored");
    removal.maxAge = 0;
    assert(jar.store(origin, removal, 161).has_value());
    auto empty = jar.cookie_header(url("https://shop.example.test/account/items"), 161);
    assert(empty.has_value());
    assert(empty.value().empty());

    auto invalid_domain = cookie("x", "y");
    invalid_domain.domain = "unrelated.test";
    auto rejected = jar.store(origin, invalid_domain, 200);
    assert(!rejected.has_value());

    CookieJarOptions small_options;
    small_options.max_cookies = 1;
    CookieJar small(small_options);
    assert(small.store(origin, cookie("one", "1"), 0).has_value());
    auto overflow = small.store(origin, cookie("two", "2"), 0);
    assert(!overflow.has_value());
}
