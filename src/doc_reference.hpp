// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
#include <string_view>

namespace cx::reference {
struct Request {
    string symbol, input, api, book, source = "auto";
    bool refresh = false;
    int limit = 40;
};
int lookup(const Request &, const Options &);

struct Query {
    string name, leaf, arguments;
    bool qualified = false;
    bool matches(std::string_view candidate) const;
};

struct Index {
    const Request &request;
    Query query;
    Path root;
    Json results = Json::array();
    Json notes = Json::array();
    Json related = Json::array();
    string scanned_digest = {};
    Json stats = Json::object();
    bool truncated = false;
    bool online = false;
    void note(const string &code, const string &message);
    bool accepts(std::string_view origin) const;
    void add(const string &name, const string &kind, const string &signature, const string &doc,
             Json source, const Json &metadata = Json::object());
};
string normalized(std::string_view text);
string bounded(std::string_view text, size_t limit);
string unqualified(const string &name);
string text(const Json &, const string &field);
string relative(const Path &root, const Path &file);
Query parse_query(string value);
void declarations(Index &, const string &file, const string &content);
void markdown(Index &, const string &file, const string &content);
void standard_library(Index &, bool offline);
} // namespace cx::reference
