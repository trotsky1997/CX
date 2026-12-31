// SPDX-License-Identifier: Apache-2.0
#include "output.hpp"

namespace cx {
string json_text(const Json &data, bool compact) {
    return data.dump(compact ? -1 : 2, ' ', false, Json::error_handler_t::replace) + "\n";
}

string trim(string s) {
    auto i = s.find_first_not_of(" \t\n\r");
    if (i == string::npos)
        return {};
    return s.substr(i, s.find_last_not_of(" \t\n\r") - i + 1);
}

string join(const Strings &v, const string &sep) {
    string s;
    for (const auto &e : v) {
        if (!s.empty())
            s += sep;
        s += e;
    }
    return s;
}
} // namespace cx
