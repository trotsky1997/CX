// SPDX-License-Identifier: Apache-2.0
#include "cxdbg_output.hpp"

namespace cx::debug {
std::string OutputText::append(std::string_view bytes, bool final) {
    pending_.append(bytes);
    std::string result;
    std::size_t i = 0;
    constexpr std::string_view replacement = "\xEF\xBF\xBD";
    while (i < pending_.size()) {
        const auto first = static_cast<unsigned char>(pending_[i]);
        if (first < 0x80) { result.push_back(pending_[i++]); continue; }
        const unsigned length = first >= 0xC2 && first <= 0xDF ? 2 : first >= 0xE0 && first <= 0xEF ? 3 : first >= 0xF0 && first <= 0xF4 ? 4 : 0;
        if (!length) { result.append(replacement); ++i; continue; }
        bool valid = true;
        for (unsigned j = 1; j < length && i + j < pending_.size(); ++j) {
            const auto next = static_cast<unsigned char>(pending_[i + j]);
            if (next < 0x80 || next > 0xBF ||
                (j == 1 && ((first == 0xE0 && next < 0xA0) || (first == 0xED && next > 0x9F) ||
                            (first == 0xF0 && next < 0x90) || (first == 0xF4 && next > 0x8F)))) valid = false;
        }
        if (!valid) { result.append(replacement); ++i; continue; }
        if (pending_.size() - i < length) {
            if (!final) break;
            result.append(replacement); i = pending_.size(); break;
        }
        result.append(pending_, i, length); i += length;
    }
    pending_.erase(0, i);
    return result;
}
}
