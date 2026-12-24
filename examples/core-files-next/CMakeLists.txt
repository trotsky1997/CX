cmake_minimum_required(VERSION 3.24)
project(cx_core_files_next LANGUAGES CXX)

add_library(cxcore_fs STATIC
  native/file_identity.cpp
  native/file_position.cpp
  native/atomic_native.cpp)
add_library(CX::CoreFS ALIAS cxcore_fs)
target_compile_features(cxcore_fs PUBLIC cxx_std_23)
target_include_directories(cxcore_fs PUBLIC
  "${CMAKE_CURRENT_SOURCE_DIR}/packages/cxcore/src"
  "${CMAKE_CURRENT_SOURCE_DIR}/packages/cxcore-fs/src")
if(WIN32)
  target_compile_definitions(cxcore_fs PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()

option(CX_CORE_FILE_EXAMPLES "Build filesystem usage examples" ON)
if(CX_CORE_FILE_EXAMPLES)
  foreach(example IN ITEMS content atomic directory position write)
    add_executable("core-file-${example}" "apps/${example}/src/main.cpp")
    target_link_libraries("core-file-${example}" PRIVATE CX::CoreFS)
  endforeach()
endif()
