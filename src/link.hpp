#pragma once
#include "cx.hpp"

namespace cx {
struct LinkResult {
    string status, digest;
    Json details;
};

// The driver writes to <output>.pending so a failed link cannot replace a running program.
LinkResult link_product(const Path &root, const Compiler &, const Options &,
                        const string &environment, const Path &output, const Path &driver,
                        const Strings &command, const Strings &objects, const string &kind,
                        const Strings &strip);
} // namespace cx
