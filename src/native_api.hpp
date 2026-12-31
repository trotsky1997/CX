// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"

namespace cx {
// A null value means no opt-in. Otherwise returns only explicitly configured
// cx-api runner fields, normalized to the existing project-model spelling.
Json native_api_configuration(const Json& native);

// For opt-in app targets: configuration flags, native.arguments, then caller
// tail arguments. The real cx-api parser applies the last supplied field value.
// Ordinary applications retain their historical caller-only argument path.
Strings native_app_arguments(const Json& native, const Strings& tail);
// The normal native launcher uses this boundary so test/debug/profile and other
// commands never acquire API service arguments incidentally.
Options native_app_run_options(const Json& native, const Options&);
// Explicit API commands select an app with authored [native.api] and reuse its runner.
void require_native_api_application(const Json& configuration);
Strings native_api_cli_arguments(const string& operation,const Strings& flags,const Strings& tail);
// CLI dispatch declaration; the owning service/worker implementation is private to its consumers.
int api_service_command(const Options&);
} // namespace cx
