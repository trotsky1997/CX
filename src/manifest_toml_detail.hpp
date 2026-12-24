#pragma once
#include "manifest.hpp"
#include <toml++/toml.hpp>

namespace cx::toml_detail {
Json to_json(const toml::node&, const string& origin, unsigned depth = 0);
}
