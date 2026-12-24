// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cxdap_transport.hpp"

#ifndef CX_HAS_IPC
#define CX_HAS_IPC 0
#endif

#if CX_HAS_IPC
#include <cx/ipc/endpoint.hpp>
#endif

namespace cx::debug {
// Serves one owned-launch DAP session on the explicit local endpoint.
int serve_dap_ipc(DapSession&, const Options&);

#if CX_HAS_IPC
// Takes ownership of one accepted local byte stream.
int serve_dap_connection(DapSession&, ipc::Connection);
#endif
} // namespace cx::debug
