// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cx/api/app.hpp>
#include <filesystem>
namespace cx_index_local {
std::expected<void,cx::api::AppError> add_local_catalog_read_routes(
    cx::api::App&,std::filesystem::path publication_root);
std::expected<void,cx::api::AppError> add_sqlite_catalog_current_route(
    cx::api::App&,std::filesystem::path database,std::string channel);
}
