# SPDX-License-Identifier: Apache-2.0
add_library(cxcore-net STATIC EXCLUDE_FROM_ALL
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/net/endpoint_impl.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/net/resolve_native.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/net/tcp_native.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/net/udp_native.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/net/deadline_io.cpp")
add_library(CX::CoreNet ALIAS cxcore-net)
target_compile_features(cxcore-net PUBLIC cxx_std_23)
target_link_libraries(cxcore-net PUBLIC CX::Core)
if(WIN32)
  target_compile_definitions(cxcore-net PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(cxcore-net PUBLIC ws2_32)
endif()
add_library(cxcore-http STATIC EXCLUDE_FROM_ALL
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/http/url_impl.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/http/headers_impl.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/http/codec_impl.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/http/body_impl.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/http/http_local_client.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/http/client_impl.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/http/server_impl.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/http/response_completion.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/http/query_impl.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/http/multipart_impl.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/http/form_impl.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/http/media_impl.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/http/form_data_impl.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/http/chunk_impl.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/http/chunk_stream_impl.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/http/range_impl.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/http/events_impl.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/http/problem_impl.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/http/conditions.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/http/cookie.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/http/negotiate.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/http/cache_policy.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/http/websocket.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/http/websocket_handshake.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/http/http2_frame.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/http/hpack.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/http/websocket_session.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/http/hpack_huffman.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/http/http2_message.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/http/http2_request_trailers.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/http/http2_graceful_goaway.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/http/http2_connection.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/http/http2_response.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/http/http2_server.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/http/content_disposition.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/http/accept_language.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/http/cookie_jar.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/http/cache_freshness.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/http/http2_priority.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/http/http2_trailers.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/http/form_writer.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/http/multipart_writer.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/http/http2_settings.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/http/stream_body_reader.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/http/http2_settings_peer.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/http/http2_response_length.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/http/router_impl.cpp")
add_library(CX::CoreHTTP ALIAS cxcore-http)
target_compile_features(cxcore-http PUBLIC cxx_std_23)
target_link_libraries(cxcore-http PUBLIC CX::CoreNet Threads::Threads)
add_library(cxcore-http-model INTERFACE)
add_library(CX::CoreHTTPModel ALIAS cxcore-http-model)
target_link_libraries(cxcore-http-model INTERFACE CX::CoreHTTP CX::CoreModel)

option(CX_CORE_HTTP_TLS "Build the optional libcurl HTTPS transport" OFF)
if(CX_CORE_HTTP_TLS)
  find_package(CURL REQUIRED)
  add_library(cxcore-http-tls STATIC EXCLUDE_FROM_ALL
    "${CMAKE_CURRENT_LIST_DIR}/../support/cx/http/tls_curl.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/../support/cx/http/tls_stream_curl.cpp")
  add_library(CX::CoreHTTPTLS ALIAS cxcore-http-tls)
  target_link_libraries(cxcore-http-tls PUBLIC CX::CoreHTTP CURL::libcurl)
endif()

option(CX_CORE_HTTP_TLS_SERVER "Build optional OpenSSL HTTPS server transport" OFF)
if(CX_CORE_HTTP_TLS_SERVER)
  find_package(OpenSSL 3 REQUIRED COMPONENTS SSL Crypto)
  add_library(cxcore-http-tls-server STATIC EXCLUDE_FROM_ALL "${CMAKE_CURRENT_LIST_DIR}/../support/cx/http/tls_server_openssl.cpp")
  add_library(CX::CoreHTTPTLSServer ALIAS cxcore-http-tls-server)
  target_compile_features(cxcore-http-tls-server PUBLIC cxx_std_23)
  target_link_libraries(cxcore-http-tls-server PUBLIC CX::CoreHTTP OpenSSL::SSL OpenSSL::Crypto)
  install(TARGETS cxcore-http-tls-server ARCHIVE DESTINATION lib COMPONENT Development OPTIONAL)
endif()

option(CX_CORE_HTTP_COMPRESSION "Build optional zlib HTTP compression" OFF)
if(CX_CORE_HTTP_COMPRESSION)
  find_package(ZLIB REQUIRED)
  add_library(cxcore-http-compression STATIC EXCLUDE_FROM_ALL
    "${CMAKE_CURRENT_LIST_DIR}/../support/cx/http/compression_zlib.cpp")
  add_library(CX::CoreHTTPCompression ALIAS cxcore-http-compression)
  target_link_libraries(cxcore-http-compression PUBLIC CX::CoreHTTP ZLIB::ZLIB)
endif()
