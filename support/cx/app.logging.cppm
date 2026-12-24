// SPDX-License-Identifier: Apache-2.0
module;
#include "cx/app/process_log_events.hpp"
export module cx.app.logging;
export import cx.app;
export import cx.logging;
export namespace cx::app {
using ::cx::app::ProcessLogStream;
using ::cx::app::ProcessLogOptions;
using ::cx::app::ProcessLogStats;
using ::cx::app::ProcessLogEvents;
using ::cx::app::log_captured_process;
}
