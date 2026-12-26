// SPDX-License-Identifier: Apache-2.0
#include "cx.hpp"
#include <iostream>
#include "output.hpp"
#include <cx/ipc/capabilities.hpp>
#include <cx/ipc/endpoint.hpp>
namespace cx {
int ipc_command(const Options& options) {
    if (options.ipc_operation != "capabilities") fail("ipc-operation","unknown IPC operation");
    const auto c = ipc::capabilities();
    Json report{{"format","cx-ipc-capabilities/1"}, {"platform",c.platform},
      {"transports",{{"unixSocket",c.unix_socket},{"namedPipe",c.named_pipe},
                     {"explicitLocalEndpoint",true},{"timedIO",c.timed_io},{"halfClose",ipc::supports_write_shutdown()}}},
      {"sharedMemory",c.shared_memory}, {"namedSemaphore",c.named_semaphore},
      {"namedEvent",c.named_event}, {"namedMutex",c.named_mutex},
      {"advisoryFileLock",c.advisory_file_lock},
      {"peer",{{"sameUserDefault",c.user_restricted_peer},{"processId",c.peer_pid},{"userId",c.peer_uid}}},
      {"messages",{{"cxipV1",c.frame_messages},{"json",c.json_model},{"capnp",c.capnp_model},
                   {"executorExchange",c.executor_exchange}, {"asyncListener",c.executor_exchange}, {"asyncMessageStream",c.executor_exchange},{"boundedLocalService",c.executor_exchange}, {"capnpApplicationRegistry",c.capnp_model},{"capnpLocalSession",c.capnp_model}, {"sharedMessageQueue",c.shared_memory&&c.named_mutex}}},
      {"protocols",{{"lsp",c.unix_socket||c.named_pipe},{"tsp",c.unix_socket||c.named_pipe},{"dap",c.unix_socket||c.named_pipe}}}};
    if (!options.out.empty()) write(path(options.out),json_text(report));
    std::cout<<json_text(report);
    return 0;
}
} // namespace cx
