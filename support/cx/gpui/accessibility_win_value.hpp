#pragma once

#ifdef _WIN32

#include "accessibility_win.hpp"

#include <windows.h>
#include <oleauto.h>

#include <cstdint>
#include <string>
#include <utility>
#include <variant>

namespace cx::gpui {

// Called by the application's own IAccessible::put_accValue on the UI thread.
// The caller retains ownership of the BSTR. A null BSTR is invalid; an allocated
// empty BSTR requests an empty value. Embedded NULs and unpaired surrogates are
// rejected before dispatch. The snapshot and application callback own the
// authorization and application-specific handling of the value change.
[[nodiscard]] inline HRESULT dispatch_msaa_value(
    AccessibilitySnapshot& snapshot, std::uint64_t node_id, BSTR value) noexcept {
    if (!value || node_id == 0) return E_INVALIDARG;

    try {
        const auto* tree = snapshot.tree();
        if (!tree) return E_FAIL;
        const auto* node = tree->find(node_id);
        if (!node) return E_INVALIDARG;
        if (!node->enabled || (node->text_selection && node->text_selection->read_only))
            return E_ACCESSDENIED;

        const UINT length = SysStringLen(value);
        std::string utf8;
        utf8.reserve(length);
        for (UINT i = 0; i < length; ++i) {
            std::uint32_t code = static_cast<std::uint16_t>(value[i]);
            if (code == 0) return E_INVALIDARG;
            if (code >= 0xD800 && code <= 0xDBFF) {
                if (i + 1 >= length) return E_INVALIDARG;
                const auto low = static_cast<std::uint16_t>(value[++i]);
                if (low < 0xDC00 || low > 0xDFFF) return E_INVALIDARG;
                code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
            } else if (code >= 0xDC00 && code <= 0xDFFF) {
                return E_INVALIDARG;
            }

            if (code <= 0x7F) {
                utf8.push_back(static_cast<char>(code));
            } else if (code <= 0x7FF) {
                utf8.push_back(static_cast<char>(0xC0 | (code >> 6)));
                utf8.push_back(static_cast<char>(0x80 | (code & 0x3F)));
            } else if (code <= 0xFFFF) {
                utf8.push_back(static_cast<char>(0xE0 | (code >> 12)));
                utf8.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
                utf8.push_back(static_cast<char>(0x80 | (code & 0x3F)));
            } else {
                utf8.push_back(static_cast<char>(0xF0 | (code >> 18)));
                utf8.push_back(static_cast<char>(0x80 | ((code >> 12) & 0x3F)));
                utf8.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
                utf8.push_back(static_cast<char>(0x80 | (code & 0x3F)));
            }
        }

        // Use the snapshot's dispatch path so role checks and callback rejection
        // apply to the same application tree as other accessibility actions.
        if (node->role != AccessibilityRole::TextInput &&
            node->role != AccessibilityRole::Checkbox &&
            node->role != AccessibilityRole::Slider &&
            node->role != AccessibilityRole::Splitter)
            return E_ACCESSDENIED;
        return snapshot.dispatch(AccessibilityValueChange{node_id, std::move(utf8)})
            ? S_OK : E_FAIL;
    } catch (...) {
        // No C++ exception may escape the COM entry point.
        return E_FAIL;
    }
}

} // namespace cx::gpui

#endif // _WIN32
