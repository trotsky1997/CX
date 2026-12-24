# SPDX-License-Identifier: Apache-2.0
add_library(cx-logging STATIC EXCLUDE_FROM_ALL
  support/cx/logging/contextual_error_events.cpp
  support/cx/logging/reconfigurable_sink.cpp
  support/cx/logging/logger.cpp
  support/cx/logging/format.cpp
  support/cx/logging/sinks.cpp
  support/cx/logging/ring_sink.cpp
  support/cx/logging/ring_cursor.cpp
  support/cx/logging/context_fields_merge.cpp
  support/cx/logging/event_level_projection.cpp
  support/cx/logging/field_query.cpp
  support/cx/logging/operation_timeline.cpp
  support/cx/logging/source_location_projection.cpp
  support/cx/logging/redacting_sink.cpp
  support/cx/logging/json_reader.cpp
  support/cx/logging/fanout_sink.cpp
  support/cx/logging/time_rotation.cpp
  support/cx/logging/context_propagation.cpp
  support/cx/logging/combined_rotation.cpp
  support/cx/logging/file_sink.cpp)
add_library(CX::Logging ALIAS cx-logging)
target_compile_features(cx-logging PUBLIC cxx_std_23)
target_link_libraries(cx-logging PUBLIC CX::Core Threads::Threads)
add_library(cx-logging-filter STATIC EXCLUDE_FROM_ALL support/cx/logging/filter.cpp support/cx/logging/category_filter.cpp)
add_library(CX::LoggingFilter ALIAS cx-logging-filter)
target_link_libraries(cx-logging-filter PUBLIC CX::Logging CX::CoreRegex)
add_library(cx-logging-async STATIC EXCLUDE_FROM_ALL support/cx/logging/async_sink.cpp)
add_library(CX::LoggingAsync ALIAS cx-logging-async)
target_link_libraries(cx-logging-async PUBLIC CX::Logging CX::CoreAsync)
install(TARGETS cx-logging cx-logging-filter cx-logging-async ARCHIVE DESTINATION lib COMPONENT Logging OPTIONAL)

add_executable(cx-logging-example EXCLUDE_FROM_ALL examples/cx-logging/main.cpp)
target_link_libraries(cx-logging-example PRIVATE CX::Logging)

target_sources(cx PRIVATE src/logging_config.cpp)
target_link_libraries(cx PRIVATE CX::Logging CX::LoggingFilter CX::LoggingAsync)

add_library(cx-app-logging STATIC EXCLUDE_FROM_ALL support/cx/app/process_log_events.cpp)
add_library(CX::CoreAppLogging ALIAS cx-app-logging)
target_link_libraries(cx-app-logging PUBLIC CX::CoreApp CX::Logging)
install(TARGETS cx-app-logging ARCHIVE DESTINATION lib COMPONENT Logging OPTIONAL)
install(FILES support/cx/app/process_log_events.hpp DESTINATION include/cx/app COMPONENT Logging)

if(TARGET cx-ipc)
  add_library(cx-ipc-logging STATIC EXCLUDE_FROM_ALL support/cx/ipc/request_logging.cpp)
  add_library(CX::IPCLogging ALIAS cx-ipc-logging)
  target_compile_features(cx-ipc-logging PUBLIC cxx_std_23)
  target_link_libraries(cx-ipc-logging PUBLIC CX::IPC CX::Logging)
  install(TARGETS cx-ipc-logging ARCHIVE DESTINATION lib COMPONENT Logging OPTIONAL)
  install(FILES support/cx/ipc/request_logging.hpp DESTINATION include/cx/ipc COMPONENT Logging)
  install(FILES support/cx/ipc.logging.cppm DESTINATION share/cx/modules COMPONENT Logging)
endif()
