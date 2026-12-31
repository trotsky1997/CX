// SPDX-License-Identifier: Apache-2.0
#include <string>
#include "codec.hpp"
#if !defined(__STDC_HOSTED__) || __STDC_HOSTED__
#include "digest_context.hpp"
#else
#include <cx/content_sha256.hpp>
#endif

namespace cx {
std::string hash(const std::string &input) {
#if !defined(__STDC_HOSTED__) || __STDC_HOSTED__
    digest_detail::Context digest(Digest::sha256);
    digest.update(input);
    return hex_bytes(digest.finish());
#else
    uint8_t bytes[32];
    cxc::content_identity::sha256_bytes(reinterpret_cast<const uint8_t *>(input.data()), input.size(), bytes);
    return hex_bytes({reinterpret_cast<const char *>(bytes), sizeof(bytes)});
#endif
}
} // namespace cx
