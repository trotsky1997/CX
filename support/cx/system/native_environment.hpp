#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "environment.hpp"
#include <cxc/system.h>

namespace cx::system {

// Linux Native child entry vector is explicitly supplied by the caller
// (for example the startup's envp). No global environ/getenv, enumeration,
// parent inheritance or mutation. CXC runtime bounds and validates the
// entire explicit vector. This is the ordinary Native API, not a claim of
// arbitrary pointer/OS-call Strict proof.
[[nodiscard]] inline EnvironmentStatus read_child_environment(
    const char* const* explicit_env,const cx::ByteBuffer& input_key,
    cx::ByteBuffer& output) noexcept {
    if(!explicit_env)return EnvironmentStatus::invalid_environment;
    environment_detail::Key key;
    EnvironmentStatus status=environment_detail::read_key(input_key,key);
    if(status!=EnvironmentStatus::ok)return status;
    unsigned char staging[63];
    const int length=cx_sys_env_get(explicit_env,key.text,staging,63u);
    if(length==-2)return EnvironmentStatus::not_found;
    if(length==-22)return EnvironmentStatus::invalid_environment;
    if(length==-75)return EnvironmentStatus::too_large;
    if(length<0||length>63)return EnvironmentStatus::native_failure;
    if(length>output.capacity())return EnvironmentStatus::insufficient_output;
    cx::ByteBuffer replacement;
    for(int i=0;i<length;++i)
        if(!replacement.try_append(static_cast<unsigned int>(staging[i])))return EnvironmentStatus::native_failure;
    return output.try_replace(replacement)?EnvironmentStatus::ok:EnvironmentStatus::insufficient_output;
}
} // namespace cx::system
