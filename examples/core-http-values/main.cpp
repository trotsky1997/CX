// SPDX-License-Identifier: Apache-2.0
#include "cx/http/headers.hpp"
#include "cx/http/url.hpp"

#include <iostream>
#include <string_view>

int main() {
    constexpr std::string_view raw_url = "https://Example.COM:8443/search?q=widgets#results";
    auto checked = cx::TextView::check(raw_url);
    if (!checked) return 1;

    auto parsed = cx::http::Url::parse(*checked);
    if (!parsed) return 1;

    cx::http::Headers headers;
    if (!headers.append("Accept", "application/json")) return 1;
    if (!headers.append("Set-Cookie", "a=1")) return 1;
    if (!headers.append("Set-Cookie", "b=2")) return 1;

    std::cout << parsed->scheme() << "://" << parsed->host() << ':' << parsed->port()
              << parsed->request_target() << '\n';
    if (auto accept = headers.first("accept")) std::cout << *accept << '\n';
    for (const auto value : headers.all("set-cookie")) std::cout << value << '\n';
    return 0;
}
