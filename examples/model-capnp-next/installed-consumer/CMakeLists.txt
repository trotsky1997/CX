# SPDX-License-Identifier: Apache-2.0
cmake_minimum_required(VERSION 3.28)
project(CXModelCapnpInstalledConsumer LANGUAGES CXX)
enable_testing()
find_package(CXModelCapnp CONFIG REQUIRED COMPONENTS BoundStreams)
add_executable(cx-model-capnp-installed-consumer main.cpp)
target_link_libraries(cx-model-capnp-installed-consumer PRIVATE CX::ModelCapnpBoundStream)
add_test(NAME cx-model-capnp-installed-consumer COMMAND cx-model-capnp-installed-consumer)
