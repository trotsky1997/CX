#pragma once
#include "cx.hpp"
namespace cx {
int project_service(const Options &);
struct CachedQuery {
    bool enabled = false, require_match = false;
    int limit = 100;
};
int cached_query(const Options &, const CachedQuery &);
int cache_command(const Path &, const Options &);
Json query_index(const Json &, const string &kind, const string &name, size_t limit = 0);
Json read_build_pair(const Path &);
void explain_build(const Path &, const Options &);
Json read_evidence(const Path &, const string &);
} // namespace cx
