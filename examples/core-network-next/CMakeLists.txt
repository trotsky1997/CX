cmake_minimum_required(VERSION 3.24)
project(cx_core_network_next LANGUAGES CXX)
add_library(cxcore INTERFACE)
add_library(CX::Core ALIAS cxcore)
target_compile_features(cxcore INTERFACE cxx_std_23)
target_include_directories(cxcore INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/packages/cxcore/src")
add_library(cxcore_net STATIC
  native/net/endpoint_impl.cpp
  native/net/resolve_native.cpp
  native/net/tcp_native.cpp
  native/net/udp_native.cpp
)
add_library(CX::CoreNet ALIAS cxcore_net)
target_link_libraries(cxcore_net PUBLIC cxcore)
target_include_directories(cxcore_net PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/packages/cxcore-net/src")
add_library(cxcore_http STATIC
  native/http/url_impl.cpp
  native/http/headers_impl.cpp
  native/http/codec_impl.cpp
  native/http/body_impl.cpp
  native/http/client_impl.cpp
  native/http/server_impl.cpp
  native/http/router_impl.cpp
)
add_library(CX::CoreHTTP ALIAS cxcore_http)
target_link_libraries(cxcore_http PUBLIC cxcore_net)
target_include_directories(cxcore_http PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/packages/cxcore-http/src")
if(WIN32)
  target_compile_definitions(cxcore_net PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(cxcore_net PUBLIC ws2_32)
endif()
option(CX_NETWORK_EXAMPLES "Build usage examples" ON)
if(CX_NETWORK_EXAMPLES)
  add_executable(core-network-resolve apps/resolve/src/main.cpp)
  target_link_libraries(core-network-resolve PRIVATE cxcore_net)
  add_executable(core-network-echo apps/echo/src/main.cpp)
  target_link_libraries(core-network-echo PRIVATE cxcore_net)
  add_executable(core-network-http-values apps/http-values/src/main.cpp)
  target_link_libraries(core-network-http-values PRIVATE cxcore_http)
  add_executable(core-network-http-codec apps/http-codec/src/main.cpp)
  target_link_libraries(core-network-http-codec PRIVATE cxcore_http)
  add_executable(core-network-http-request apps/http-request/src/main.cpp)
  target_link_libraries(core-network-http-request PRIVATE cxcore_http)
  add_executable(core-network-http-serve-one apps/http-serve-one/src/main.cpp)
  target_link_libraries(core-network-http-serve-one PRIVATE cxcore_http)
endif()
