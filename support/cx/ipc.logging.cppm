// SPDX-License-Identifier: Apache-2.0
module;
#include "cx/ipc/request_logging.hpp"
export module cx.ipc.logging;
export import cx.ipc;
export import cx.logging;
export namespace cx::ipc {
using ::cx::ipc::RequestLogStats;
using ::cx::ipc::execute_logged;
}
