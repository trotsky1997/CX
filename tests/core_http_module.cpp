import cx.core;
import cx.net;
import cx.http;

#include <cassert>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

int main() {
    using namespace cx::http;

    // URL parsing owns its components and preserves the request target.
    auto parsed_url = Url::parse("https://example.test:8443/a/b?x=1#section");
    assert(parsed_url.has_value());
    Url url = std::move(parsed_url).value();
    assert(url.scheme() == "https");
    assert(url.host() == "example.test");
    assert(url.port() == 8443);
    assert(url.explicit_port());
    assert(url.secure());
    assert(url.path() == "/a/b");
    assert(url.query() == "x=1");
    assert(url.fragment() == "section");
    assert(url.request_target() == "/a/b?x=1");
    auto invalid_url = Url::parse("not a URL");
    assert(!invalid_url.has_value());

    // Header names are matched without case sensitivity; values retain order.
    Headers headers;
    assert(headers.append("X-Trace", "first"));
    assert(headers.append("x-trace", "second"));
    assert(headers.first("X-TRACE").value() == "first");
    auto traces = headers.all("x-trace");
    assert(traces.size() == 2);
    assert(traces[0] == "first" && traces[1] == "second");
    assert(headers.set("X-Trace", "replacement"));
    assert(headers.size() == 1);
    assert(headers.first("x-trace").value() == "replacement");
    auto bad_header = headers.append("bad name", "value");
    assert(!bad_header.has_value());
    headers.erase("X-TRACE");
    assert(headers.size() == 0);

    // Query parsing, duplicate keys, no-value entries, mutation and encoding.
    QueryOptions query_options;
    query_options.plus_as_space = true;
    auto parsed_query = Query::parse_utf8("name=Ada+Lovelace&flag&name=Grace%20Hopper", query_options);
    assert(parsed_query.has_value());
    Query query = std::move(parsed_query).value();
    assert(query.size() == 3);
    assert(query.contains("flag"));
    assert(query.count("name") == 2);
    assert(query.first_value("name").value() == "Ada Lovelace");
    auto flags = query.all_values("flag");
    assert(flags.size() == 1 && !flags[0].has_value());
    assert(query.append_utf8("empty", std::string_view{}));
    assert(query.set_utf8("flag", std::string_view("yes")));
    assert(query.count("flag") == 1);
    assert(query.first_value("flag").value() == "yes");
    auto encoded_query = query.encode(query_options);
    assert(encoded_query.has_value());
    assert(encoded_query.value().find("name=Ada+Lovelace") != std::string::npos);
    assert(encoded_query.value().find("flag=yes") != std::string::npos);
    assert(query.remove("name") == 2);
    assert(!query.contains("name"));
    auto malformed_query = Query::parse_utf8("x=%Q0");
    assert(!malformed_query.has_value());

    // Request is a value type: copying retains independently owned fields/body.
    Request request;
    request.method = "POST";
    request.target = "/items?mode=raw";
    assert(request.headers.append("Content-Type", "text/plain"));
    request.body = {std::byte{'o'}, std::byte{'k'}};
    Request copied_request = request;
    request.target = "/changed";
    request.body[0] = std::byte{'n'};
    assert(copied_request.method == "POST");
    assert(copied_request.target == "/items?mode=raw");
    assert(copied_request.body.size() == 2);
    assert(copied_request.body[0] == std::byte{'o'});
    assert(copied_request.headers.first("content-type").value() == "text/plain");

    // Problem serialization and response construction stay entirely in memory.
    Problem problem;
    problem.type = "https://example.test/problems/invalid-item";
    problem.title = "Invalid item";
    problem.status = 422;
    problem.detail = "The supplied value is invalid.";
    problem.instance = "/requests/abc";
    problem.errors.push_back({"name", "required", "Name is required."});
    auto json = serialize_problem_json(problem);
    assert(json.has_value());
    assert(json.value().find("\"status\":422") != std::string::npos);
    assert(json.value().find("\"path\":\"name\"") != std::string::npos);
    auto response = build_problem_response(problem);
    assert(response.has_value());
    assert(response->status == 422);
    assert(response->headers.first("content-type").value() == kProblemMediaType);
    assert(response->headers.first("content-length").has_value());
    assert(response->body.size() == json->size());

    Problem invalid_problem = problem;
    invalid_problem.status = 99;
    auto invalid_json = serialize_problem_json(invalid_problem);
    assert(!invalid_json.has_value());

    return 0;
}
