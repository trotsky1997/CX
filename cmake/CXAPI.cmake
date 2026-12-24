# SPDX-License-Identifier: Apache-2.0
add_library(cx-api STATIC EXCLUDE_FROM_ALL
  support/cx/api/stream_test_client.cpp support/cx/api/metrics_export.cpp support/cx/api/shutdown_hooks.cpp support/cx/api/openapi_components.cpp support/cx/api/app.cpp support/cx/api/background_tasks.cpp support/cx/api/route_group.cpp support/cx/api/lifespan.cpp support/cx/api/openapi.cpp support/cx/api/response_variants.cpp support/cx/api/documentation.cpp support/cx/api/docs_page.cpp support/cx/api/test_client.cpp support/cx/api/async_handler.cpp support/cx/api/access_policy.cpp support/cx/api/cors.cpp support/cx/api/errors.cpp support/cx/api/server.cpp support/cx/api/negotiate_response.cpp support/cx/api/openapi_client.cpp support/cx/api/pagination.cpp support/cx/api/runner.cpp support/cx/api/request_id.cpp support/cx/api/rate_limit.cpp support/cx/api/conditional.cpp support/cx/api/bearer.cpp support/cx/api/idempotency.cpp support/cx/api/openapi_schema_refs.cpp)
add_library(CX::API ALIAS cx-api)
target_sources(cx-api PRIVATE
  support/cx/api/model_validation.cpp
  support/cx/api/route_group_composition.cpp
  support/cx/api/openapi_path_parameters.cpp
  support/cx/api/language_negotiation.cpp)
target_sources(cx-api PRIVATE support/cx/api/cursor_page_request.cpp support/cx/api/sse_resume_buffer.cpp support/cx/api/openapi_operation_lookup.cpp support/cx/api/typed_response_negotiation.cpp)
target_sources(cx-api PRIVATE support/cx/api/openapi_examples.cpp support/cx/api/response_models.cpp
  support/cx/api/metrics.cpp support/cx/api/worker_plan.cpp support/cx/api/worker_process.cpp support/cx/api/lifespan_dependencies.cpp)
target_compile_features(cx-api PUBLIC cxx_std_23)
target_link_libraries(cx-api PUBLIC CX::CoreHTTP CX::CoreHTTPModel CX::Model CX::CoreAsync CX::CoreApp Threads::Threads)
install(TARGETS cx-api ARCHIVE DESTINATION lib COMPONENT API OPTIONAL)

if(TARGET CX::CoreHTTPTLSServer)
  add_library(cx-api-tls-server STATIC EXCLUDE_FROM_ALL support/cx/api/tls_server.cpp)
  add_library(CX::APITLSServer ALIAS cx-api-tls-server)
  target_compile_features(cx-api-tls-server PUBLIC cxx_std_23)
  target_link_libraries(cx-api-tls-server PUBLIC CX::API CX::CoreHTTPTLSServer)
  install(TARGETS cx-api-tls-server ARCHIVE DESTINATION lib COMPONENT API OPTIONAL)
endif()

if(TARGET CX::IPC)
  add_library(cx-api-worker-control STATIC EXCLUDE_FROM_ALL
    support/cx/api/worker_ipc_control.cpp
    support/cx/api/worker_endpoint.cpp
    support/cx/api/worker_endpoint_pool.cpp
    support/cx/api/worker_http_forward.cpp
    support/cx/api/worker_http_proxy.cpp
    support/cx/api/controlled_worker_runner.cpp
    support/cx/api/cooperative_worker_group.cpp)
  add_library(CX::APIWorkerControl ALIAS cx-api-worker-control)
  target_compile_features(cx-api-worker-control PUBLIC cxx_std_23)
  target_link_libraries(cx-api-worker-control PUBLIC CX::API CX::IPC Threads::Threads)
  install(TARGETS cx-api-worker-control ARCHIVE DESTINATION lib COMPONENT API OPTIONAL)
endif()

add_library(cx-api-logging STATIC EXCLUDE_FROM_ALL support/cx/api/access_log.cpp)
add_library(CX::APILogging ALIAS cx-api-logging)
target_compile_features(cx-api-logging PUBLIC cxx_std_23)
target_link_libraries(cx-api-logging PUBLIC CX::API CX::Logging)
install(TARGETS cx-api-logging ARCHIVE DESTINATION lib COMPONENT API OPTIONAL)

add_executable(cx-api-example EXCLUDE_FROM_ALL examples/cx-api/main.cpp)
target_link_libraries(cx-api-example PRIVATE CX::API CX::Logging CX::APILogging)
if(TARGET CX::APIWorkerControl)
  target_compile_definitions(cx-api-example PRIVATE CX_API_MANAGED_WORKERS=1)
  target_link_libraries(cx-api-example PRIVATE CX::APIWorkerControl)
endif()

add_executable(cx-api-parameters-example EXCLUDE_FROM_ALL examples/cx-api-parameters/main.cpp)
target_link_libraries(cx-api-parameters-example PRIVATE CX::API)

add_executable(cx-api-composed-example EXCLUDE_FROM_ALL examples/cx-api-composed/main.cpp)
target_link_libraries(cx-api-composed-example PRIVATE CX::API)

add_executable(cx-api-sse-example EXCLUDE_FROM_ALL examples/cx-api-sse/main.cpp)
target_link_libraries(cx-api-sse-example PRIVATE CX::API)

add_library(cx-api-files STATIC EXCLUDE_FROM_ALL support/cx/api/static_mount.cpp)
add_library(CX::APIFiles ALIAS cx-api-files)
target_link_libraries(cx-api-files PUBLIC CX::API CX::CoreFS)
install(TARGETS cx-api-files ARCHIVE DESTINATION lib COMPONENT API OPTIONAL)
add_executable(cx-api-files-example EXCLUDE_FROM_ALL examples/cx-api-files/main.cpp)
target_link_libraries(cx-api-files-example PRIVATE CX::APIFiles)

add_executable(cx-api-upload-example EXCLUDE_FROM_ALL examples/cx-api-upload/main.cpp)
target_link_libraries(cx-api-upload-example PRIVATE CX::API)

add_executable(cx-api-cors-example EXCLUDE_FROM_ALL examples/cx-api/cors.cpp)
target_link_libraries(cx-api-cors-example PRIVATE CX::API)
if(TARGET CX::CoreHTTPCompression)
  add_library(cx-api-compression INTERFACE)
  add_library(CX::APICompression ALIAS cx-api-compression)
  target_link_libraries(cx-api-compression INTERFACE CX::API CX::CoreHTTPCompression)
endif()
add_executable(cx-api-websocket-example EXCLUDE_FROM_ALL examples/cx-api-websocket/main.cpp)
target_link_libraries(cx-api-websocket-example PRIVATE CX::API)

add_executable(cx-native-api-union-response EXCLUDE_FROM_ALL examples/cx-native-api-union-response/main.cpp)
target_link_libraries(cx-native-api-union-response PRIVATE CX::API)
