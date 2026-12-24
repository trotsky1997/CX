# SPDX-License-Identifier: Apache-2.0
# Optional ordinary C++ consumption of the current filesystem source API.
# It does not add filesystem/native dependencies to the foundational Core API.
add_library(cxcore-fs STATIC EXCLUDE_FROM_ALL
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/fs/file_identity.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/fs/watch.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/fs/mapped_file.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/fs/mapped_write.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/fs/file_position.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/fs/file_random.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/fs/atomic_native.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/fs/durable_native.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/fs/tree_native.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/fs/file_transaction.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/../support/cx/fs/watch_changes.cpp")
add_library(CX::CoreFS ALIAS cxcore-fs)
target_compile_features(cxcore-fs PUBLIC cxx_std_23)
target_link_libraries(cxcore-fs PUBLIC CX::Core CX::CoreAsync)
target_include_directories(cxcore-fs PUBLIC
  "$<BUILD_INTERFACE:${CMAKE_CURRENT_LIST_DIR}/../support>")
if(WIN32)
  target_compile_definitions(cxcore-fs PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()

option(CX_CORE_FILE_EXAMPLES "Build the current Core filesystem usage examples" OFF)
if(CX_CORE_FILE_EXAMPLES)
  foreach(example IN ITEMS content atomic directory position write)
    add_executable("cx-core-file-${example}"
      "${CMAKE_CURRENT_LIST_DIR}/../examples/core-files-next/apps/${example}/src/main.cpp")
    target_link_libraries("cx-core-file-${example}" PRIVATE CX::CoreFS)
  endforeach()
endif()
