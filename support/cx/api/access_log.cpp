// SPDX-License-Identifier: Apache-2.0
#include "access_log.hpp"

#include <cx/api/errors.hpp>
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <string_view>
#include <vector>

namespace cx::api {
namespace {
using Clock=std::chrono::steady_clock;
using cx::logging::Field;
using cx::logging::Level;

Level response_level(unsigned status,const AccessLogOptions& options) {
    if(status>=500) return options.server_error;
    if(status>=400) return options.client_error;
    return options.success;
}

void record(cx::logging::Logger& logger,const AccessLogOptions& options,
    const cx::http::Request& request,unsigned status,bool streaming,
    Clock::time_point started) noexcept {
    try {
        const auto level=response_level(status,options);
        if(!logger.enabled(level)) return;
        const auto elapsed=std::chrono::duration_cast<std::chrono::microseconds>(
            Clock::now()-started).count();
        std::vector<Field> fields{
            {"method",request.method},
            {"status",static_cast<std::uint64_t>(status)},
            {"handler_us",static_cast<std::uint64_t>(std::max<std::int64_t>(0,elapsed))},
            {"streaming",streaming}};
        if(options.include_path) {
            const auto path=std::string_view(request.target).substr(0,request.target.find_first_of("?#"));
            fields.push_back({"path",std::string(path.substr(0,options.max_path_bytes))});
            if(path.size()>options.max_path_bytes) fields.push_back({"path_truncated",true});
        }
        (void)logger.log(level,options.category,"HTTP response prepared",fields);
    } catch(...) {
        // A sink or field allocation failure must not replace an HTTP result.
    }
}
} // namespace

std::expected<cx::http::Middleware,AccessLogError> access_log(
    std::shared_ptr<cx::logging::Logger> logger,AccessLogOptions options) {
    if(!logger) return std::unexpected(AccessLogError::missing_logger);
    if(options.category.empty() || options.category.size()>logger->limits().max_category_bytes ||
       (options.include_path && options.max_path_bytes==0))
        return std::unexpected(AccessLogError::invalid_options);

    return cx::http::Middleware{
        [logger=std::move(logger),options=std::move(options)]
        (const cx::http::Request& request,const cx::http::Handler& next) {
            const auto started=Clock::now();
            try {
                auto response=next(request);
                record(*logger,options,request,response.status,response.stream.has_value(),started);
                return response;
            } catch(const HttpError& error) {
                const auto declared=error.problem().status;
                record(*logger,options,request,declared>=400 && declared<=599?declared:500,false,started);
                throw;
            } catch(...) {
                record(*logger,options,request,500,false,started);
                throw;
            }
        }};
}
} // namespace cx::api
