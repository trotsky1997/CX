// SPDX-License-Identifier: Apache-2.0
#include "logging.hpp"
namespace cx::gpui {
bool UiLog::record(cx::logging::Level level,std::string_view operation,
                   std::span<const cx::logging::Field> fields) const {
    if(!logger_) return true;
    const auto result=logger_->log(level,"cx.gpui",operation,fields);
    return result && result->failures.empty();
}
}
