// SPDX-License-Identifier: Apache-2.0
module;
#include <chrono>
#include <optional>
#include <mutex>
#include <condition_variable>
#include <future>
#include <functional>
#include <vector>
#include <memory>
#include <stop_token>
#include <cx/ipc/frame.hpp>
#include <cx/async/executor.hpp>
export module cx.ipc.async;
export import cx.ipc;
export import cx.async;
export extern "C++" {
#include "cx/ipc/async_exchange.hpp"
#include "cx/ipc/async_listener.hpp"
#include "cx/ipc/async_message_stream.hpp"
#include "cx/ipc/local_service.hpp"
#include "cx/ipc/service_lifecycle_context.hpp"
}
