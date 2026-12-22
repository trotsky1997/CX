cmake_minimum_required(VERSION 3.23)
project(header_sets VERSION 1.0 LANGUAGES CXX)
add_subdirectory(lib)
# The source property belongs to lib's CMake directory. This independent root
# target must still compile the same, ordinary C++ source file.
add_library(scope_probe OBJECT lib/header_impl.cpp)
# The existing HEADERS set retains lib/ as its first, implicit BASE_DIRS.
# FILES in this later declaration are still relative to this source directory.
target_sources(answer PUBLIC FILE_SET HEADERS FILES lib/extra.hpp)
get_target_property(own_sets answer HEADER_SETS)
get_target_property(interface_sets answer INTERFACE_HEADER_SETS)
get_target_property(ordinary_sources answer SOURCES)
if(NOT own_sets STREQUAL "HEADERS;detail")
  message(FATAL_ERROR "incorrect own header sets")
endif()
if(NOT interface_sets STREQUAL "HEADERS;consumer")
  message(FATAL_ERROR "incorrect interface header sets")
endif()
if(NOT ordinary_sources STREQUAL "answer.cpp;header_impl.cpp")
  message(FATAL_ERROR "FILE_SET polluted SOURCES")
endif()
set(CONFIG_VALUE 7)
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  set(CONFIG_VALUE 9)
endif()
configure_file(config.hpp.in "${CMAKE_CURRENT_BINARY_DIR}/config.hpp" @ONLY)
target_sources(answer PUBLIC FILE_SET config TYPE HEADERS
  BASE_DIRS "${CMAKE_CURRENT_BINARY_DIR}"
  FILES "${CMAKE_CURRENT_BINARY_DIR}/config.hpp")
add_executable(app app/main.cpp)
target_link_libraries(app PRIVATE answer)
