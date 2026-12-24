// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <string>
#include <string_view>

namespace cx::debug {
// Child streams are byte streams. Keep a split UTF-8 sequence between reads;
// replace malformed sequences before putting their text into JSON events.
class OutputText {
    std::string pending_;
public:
    std::string append(std::string_view bytes, bool final = false);
};
}
