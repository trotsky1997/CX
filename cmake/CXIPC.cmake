# SPDX-License-Identifier: Apache-2.0
if(WIN32 OR CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_library(cx-ipc STATIC EXCLUDE_FROM_ALL
    support/cx/ipc/request_batch.cpp
    support/cx/ipc/request_multiplexer.cpp
    support/cx/ipc/request_client.cpp
    support/cx/ipc/frame_service.cpp
    support/cx/ipc/mailbox_event_wait_set.cpp
    support/cx/ipc/named_latch.cpp
    support/cx/ipc/shared_event_stream.cpp
    support/cx/ipc/frame_subscription.cpp
    support/cx/ipc/request_pipeline_context.cpp
    support/cx/ipc/local_request_context.cpp
    support/cx/ipc/shared_mailbox.cpp
    support/cx/ipc/shared_record.cpp
    support/cx/ipc/endpoint.cpp
    support/cx/ipc/frame.cpp
    support/cx/ipc/message_stream.cpp
    support/cx/ipc/request_state.cpp
    support/cx/ipc/mailbox.cpp
    support/cx/ipc/message_deadline.cpp
    support/cx/ipc/file_lock.cpp
    support/cx/ipc/message_queue.cpp)
  add_library(CX::IPC ALIAS cx-ipc)
  target_link_libraries(cx-ipc PUBLIC CX::Core CX::CoreApp Threads::Threads)
  target_compile_features(cx-ipc PUBLIC cxx_std_23)
  if(WIN32)
    target_sources(cx-ipc PRIVATE support/cx/ipc/connection_win.cpp
      support/cx/ipc/shared_memory_win.cpp support/cx/ipc/semaphore_win.cpp support/cx/ipc/named_event_win.cpp support/cx/ipc/named_mutex_win.cpp)
    target_compile_definitions(cx-ipc PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(cx-ipc PUBLIC advapi32)
  else()
    target_sources(cx-ipc PRIVATE support/cx/ipc/connection_linux.cpp
      support/cx/ipc/shared_memory_linux.cpp support/cx/ipc/semaphore_linux.cpp support/cx/ipc/named_event_linux.cpp support/cx/ipc/named_mutex_linux.cpp)
    target_link_libraries(cx-ipc PUBLIC rt)
  endif()
  add_library(cx-ipc-async STATIC EXCLUDE_FROM_ALL support/cx/ipc/async_exchange.cpp support/cx/ipc/async_listener.cpp support/cx/ipc/async_message_stream.cpp support/cx/ipc/service_lifecycle_context.cpp support/cx/ipc/local_service.cpp)
  add_library(CX::IPCAsync ALIAS cx-ipc-async)
  target_link_libraries(cx-ipc-async PUBLIC CX::IPC CX::CoreAsync)
  add_library(cx-ipc-model INTERFACE)
  add_library(CX::IPCModel ALIAS cx-ipc-model)
  target_link_libraries(cx-ipc-model INTERFACE CX::IPC CX::Model CX::ModelCapnpBinding)
  add_library(cx-ipc-capnp-service STATIC EXCLUDE_FROM_ALL support/cx/ipc/capnp_service.cpp support/cx/ipc/capnp_service_registry.cpp support/cx/ipc/capnp_service_session.cpp support/cx/ipc/capnp_multiplex.cpp support/cx/ipc/capnp_service_router.cpp support/cx/ipc/local_service_registration.cpp)
  add_library(CX::IPCCapnpService ALIAS cx-ipc-capnp-service)
  target_sources(cx-ipc-capnp-service PRIVATE
    support/cx/ipc/capnp_pending_call_group.cpp support/cx/ipc/capnp_client.cpp)
  target_link_libraries(cx-ipc-capnp-service PUBLIC CX::IPCAsync CX::ModelCapnpRPC)
  add_library(cx-ipc-capnp-standard STATIC EXCLUDE_FROM_ALL support/cx/ipc/capnp_standard_transport.cpp support/cx/ipc/standard_rpc_owned_pump.cpp)
  add_library(CX::IPCCapnpStandard ALIAS cx-ipc-capnp-standard)
  target_link_libraries(cx-ipc-capnp-standard PUBLIC CX::IPC CX::ModelCapnpStandardRPC)
  add_executable(cx-ipc-capnp-service-example EXCLUDE_FROM_ALL examples/ipc-capnp-service/main.cpp)
  set_target_properties(cx-ipc-capnp-service-example PROPERTIES OUTPUT_NAME cx-ipc-capnp-service)
  target_link_libraries(cx-ipc-capnp-service-example PRIVATE CX::IPCCapnpService)
  add_executable(cx-ipc-example EXCLUDE_FROM_ALL examples/ipc/main.cpp)
  target_link_libraries(cx-ipc-example PRIVATE CX::IPC)
  install(TARGETS cx-ipc cx-ipc-async cx-ipc-capnp-service cx-ipc-capnp-standard ARCHIVE DESTINATION lib COMPONENT IPC OPTIONAL)
  install(FILES support/cx/ipc/capnp.hpp support/cx/ipc/capnp_pending_call_group.hpp
    support/cx/ipc/capnp_client.hpp support/cx/ipc/capnp_standard_transport.hpp support/cx/ipc/standard_rpc_owned_pump.hpp DESTINATION include/cx/ipc COMPONENT IPC)
endif()
