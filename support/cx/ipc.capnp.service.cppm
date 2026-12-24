// SPDX-License-Identifier: Apache-2.0
module;
#include <map>
#include <optional>
#include <utility>
#include <algorithm>
#include <cx/model/capnp_model.hpp>
#include <cx/ipc/shared_event_stream.hpp>
#include <chrono>
#include <cstdint>
#include <expected>
#include <memory>
#include <vector>
#include <stop_token>
#include <variant>
#include <cx/ipc/frame.hpp>
#include <cx/model/capnp_dispatch.hpp>
export module cx.ipc.capnp.service;
export import cx.ipc;
export import cx.ipc.async;
export import cx.model.capnp.rpc;
export extern "C++" {
#include "cx/ipc/capnp_service.hpp"
#include "cx/ipc/capnp_service_registry.hpp"
#include "cx/ipc/capnp_service_session.hpp"
#include "cx/ipc/capnp_multiplex.hpp"
#include "cx/ipc/capnp_pending_call_group.hpp"
#include "cx/ipc/capnp_client.hpp"
#include "cx/ipc/capnp_service_router.hpp"
#include "cx/ipc/capnp_event_codec.hpp"
#include "cx/ipc/local_service_registration.hpp"
}
