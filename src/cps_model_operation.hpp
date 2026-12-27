// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <string>
#include <string_view>
namespace cx {
// Borrow only the caller's live lvalue. Consume synchronously before
// owner mutation/reallocation; preserve the full counted byte extent.
inline std::string_view borrow_cps_model_operation(const std::string& owner) noexcept {
    return std::string_view(owner.data(), owner.size());
}
std::string_view borrow_cps_model_operation(std::string&&)=delete;
std::string_view borrow_cps_model_operation(const std::string&&)=delete;
inline bool cps_model_operation(std::string_view operation) {
    return operation=="inspect" || operation=="import" || operation=="resolve" ||
           operation=="export" || operation=="export-split" || operation=="capabilities";
}
} // namespace cx
