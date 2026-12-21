cmake_minimum_required(VERSION 3.24)
project(cx VERSION 0.1.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED YES)
set(CMAKE_CXX_EXTENSIONS NO)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

set(CX_CXC_SDK "" CACHE PATH "Native CXC prefix to include in the build and install tree")
if(CX_CXC_SDK)
  find_package(Python3 3.11 REQUIRED COMPONENTS Interpreter)
  if(WIN32)
    set(CX_CXC_HOST windows)
  else()
    set(CX_CXC_HOST linux)
  endif()
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${CX_CXC_SDK}/share/cxc/sdk.json" tools/cxc_sdk.py)
  execute_process(
    COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/tools/cxc_sdk.py"
            "${CX_CXC_SDK}" "${CMAKE_BINARY_DIR}/lib/cxc" "${CX_CXC_HOST}"
    COMMAND_ERROR_IS_FATAL ANY)
  install(DIRECTORY "${CMAKE_BINARY_DIR}/lib/cxc" DESTINATION lib
          USE_SOURCE_PERMISSIONS COMPONENT Runtime)
endif()

file(SHA256 "${CMAKE_CURRENT_SOURCE_DIR}/third_party/include/toml++/toml.hpp" tomlhash)
if(NOT tomlhash STREQUAL "6b5172ad4dd6519aec67b919181fa7a38a2234131e5b2afa232dfe444819783e")
  message(FATAL_ERROR "The vendored toml++ 3.4.0 header has changed")
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS schema/cx.schema.json)
file(READ schema/cx.schema.json CX_SCHEMA)
configure_file(schema/cx.schema.json schema/cx.schema.json COPYONLY)
configure_file(src/schema.hpp.in generated/schema.hpp @ONLY)
configure_file(support/cx/test.hpp support/cx/test.hpp COPYONLY)
configure_file(support/cx/trace.hpp support/cx/trace.hpp COPYONLY)
configure_file(support/cx/session.hpp support/cx/session.hpp COPYONLY)
configure_file(support/cx/boundary.hpp support/cx/boundary.hpp COPYONLY)
configure_file(support/cx/device.hpp support/cx/device.hpp COPYONLY)
if(WIN32)
  configure_file(support/cx/cuda/clang-mingw/crt/math_functions.hpp
                 support/cx/cuda/clang-mingw/crt/math_functions.hpp COPYONLY)
endif()
configure_file(support/cx/criteria.hpp support/cx/criteria.hpp COPYONLY)
configure_file(support/cx/safety.hpp support/cx/safety.hpp COPYONLY)
foreach(core_file IN ITEMS core.hpp core.cppm core/scalar.hpp core/bounded.hpp core/memory.hpp
                           core/io.hpp core/async.hpp core/model.hpp core/contracts.json)
  configure_file(support/cx/${core_file} support/cx/${core_file} COPYONLY)
endforeach()
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/cx-index/index.json")
  configure_file(cx-index/index.json cx-index/index.json COPYONLY)
  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/cx-index/sources")
    file(COPY cx-index/sources DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/cx-index")
  endif()
endif()
configure_file(third_party/include/nlohmann/json.hpp third_party/include/nlohmann/json.hpp COPYONLY)

# CX locates this adapter relative to its executable. Ship sources only,
# without importing Python modules or running Lean at configure/build time.
set(CX_FORMAL_SOURCES
  support/formal/main.py support/formal/project.py support/formal/evidence.py
  support/formal/verify.py support/formal/kernel.py support/formal/Checker.lean
  support/formal/runner.py support/formal/extract.py support/formal/transform.py
  support/formal/search.py)
foreach(source IN LISTS CX_FORMAL_SOURCES)
  configure_file("${source}" "${source}" COPYONLY)
  if(CMAKE_CONFIGURATION_TYPES)
    # Multi-config generators put cx in bin/<configuration>/.
    configure_file("${source}" "bin/${source}" COPYONLY)
  endif()
endforeach()

add_executable(cx src/main.cpp src/arguments.cpp src/config.cpp src/manifest.cpp src/toml.cpp src/system.cpp src/child.cpp src/codec.cpp src/digest.cpp src/project.cpp src/plan.cpp src/build.cpp src/module_cache.cpp src/link.cpp src/cuda.cpp src/wasm.cpp src/cross.cpp src/commands.cpp src/catalog.cpp src/conan.cpp src/conan_recipe.cpp src/conan_version.cpp src/index.cpp src/dependencies.cpp src/cache.cpp src/environment.cpp src/features.cpp src/distribution.cpp src/runner.cpp src/scenario.cpp src/review.cpp src/developer.cpp src/lint.cpp src/migrate.cpp src/migration_ir.cpp src/cmake_syntax.cpp src/cmake_eval.cpp src/cmake_values.cpp src/cmake_files.cpp src/cmake_run.cpp src/cmake_match.cpp src/cmake_targets.cpp src/cmake_lower.cpp src/cmake_project.cpp src/ninja_frontend.cpp src/ninja_lower.cpp src/export.cpp src/transition.cpp src/inputs.cpp src/native.cpp src/analysis.cpp src/service.cpp src/sdk.cpp src/safety.cpp src/strict.cpp src/ast.cpp src/doc.cpp src/trace.cpp src/ci.cpp src/tune.cpp src/snapshot.cpp src/preview.cpp src/output.cpp src/explain.cpp src/audit.cpp src/planning.cpp src/remote.cpp src/source_archive.cpp src/registry_git.cpp src/registry.cpp src/upstream.cpp src/recipe.cpp src/source_patch.cpp src/materialize.cpp src/registry_build.cpp src/vendor.cpp src/boundary.cpp)
target_include_directories(cx SYSTEM PRIVATE third_party/include)
target_include_directories(cx PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
# Clang's C++ ABI is confined to this short-lived process.
find_program(CX_CLANGXX NAMES clang++ REQUIRED)
find_program(CX_LLVM_CONFIG NAMES llvm-config REQUIRED)
execute_process(COMMAND "${CX_LLVM_CONFIG}" --includedir OUTPUT_VARIABLE CX_LLVM_INCLUDE
                OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${CX_LLVM_CONFIG}" --libdir OUTPUT_VARIABLE CX_LLVM_LIB
                OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
set(CX_LLVM_EXTRA)
if(NOT MINGW AND NOT CX_LLVM_INCLUDE STREQUAL "/usr/include")
  list(APPEND CX_LLVM_EXTRA -isystem "${CX_LLVM_INCLUDE}")
endif()
set(CX_LLVM_LINK -lLLVM)
if(MINGW)
  execute_process(COMMAND "${CX_LLVM_CONFIG}" --version OUTPUT_VARIABLE CX_LLVM_VERSION
                  OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
  string(REGEX MATCH "^[0-9]+" CX_LLVM_MAJOR "${CX_LLVM_VERSION}")
  set(CX_LLVM_LINK "-lLLVM-${CX_LLVM_MAJOR}" -fuse-ld=lld -Wl,--no-insert-timestamp)
  enable_language(RC)
  # Keep SDK include paths and CXX definitions out of windres's preprocessor.
  # Its default shell pipeline splits absolute paths at spaces.
  set(CX_WIN_RESOURCE "${CMAKE_CURRENT_BINARY_DIR}/generated/windows.rc.obj")
  add_custom_command(OUTPUT "${CX_WIN_RESOURCE}"
    COMMAND "${CMAKE_RC_COMPILER}" --use-temp-file -O coff windows.rc "${CX_WIN_RESOURCE}"
    DEPENDS src/windows.rc src/windows.manifest
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/src" VERBATIM)
  add_custom_target(cx-win-resource DEPENDS "${CX_WIN_RESOURCE}")
  set_source_files_properties("${CX_WIN_RESOURCE}" PROPERTIES EXTERNAL_OBJECT TRUE GENERATED TRUE)
  target_sources(cx PRIVATE "${CX_WIN_RESOURCE}" src/windows.cpp)
  add_executable(cx-gcc-driver src/windows_driver.cpp "${CX_WIN_RESOURCE}")
  add_dependencies(cx cx-win-resource)
  add_dependencies(cx-gcc-driver cx-win-resource)
  target_link_options(cx-gcc-driver PRIVATE -municode -static -Wl,--no-insert-timestamp -s)
  target_include_directories(cx PRIVATE "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>")
  target_link_libraries(cx PRIVATE shell32 userenv advapi32)
  target_compile_definitions(cx PRIVATE _WIN32_WINNT=0x0A00 WINVER=0x0A00)
  target_link_options(cx PRIVATE -Wl,--stack,16777216 -Wl,--no-insert-timestamp)
endif()
set(CX_WORKER "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/cx-clang-worker${CMAKE_EXECUTABLE_SUFFIX}")
add_custom_command(OUTPUT "${CX_WORKER}"
  COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}"
  COMMAND "${CX_CLANGXX}" -std=c++23 -O1 -g0 ${CX_LLVM_EXTRA}
          "${CMAKE_CURRENT_SOURCE_DIR}/src/clang_worker.cpp"
          -L "${CX_LLVM_LIB}" -lclang-cpp ${CX_LLVM_LINK} -o "${CX_WORKER}"
  DEPENDS src/clang_worker.cpp VERBATIM)
add_custom_target(cx-compiler-worker ALL DEPENDS "${CX_WORKER}")
if(NOT MINGW)
  add_dependencies(cx cx-compiler-worker)
endif()
find_package(SQLite3 REQUIRED)
find_package(LibArchive REQUIRED)
if(WIN32)
  target_link_libraries(cx PRIVATE bcrypt)
else()
  find_package(OpenSSL REQUIRED COMPONENTS Crypto)
  target_link_libraries(cx PRIVATE OpenSSL::Crypto)
endif()
find_library(CX_YAML yaml REQUIRED)
if(TARGET SQLite3::SQLite3)
  set(CX_SQLITE SQLite3::SQLite3)
else()
  set(CX_SQLITE SQLite::SQLite3)
endif()
target_link_libraries(cx PRIVATE ${CX_SQLITE} LibArchive::LibArchive "${CX_YAML}")
target_compile_definitions(cx PRIVATE CX_VERSION="${PROJECT_VERSION}-dev" NOMINMAX WIN32_LEAN_AND_MEAN)
target_precompile_headers(cx PRIVATE <nlohmann/json.hpp> <filesystem> <iostream> <fstream> <regex> <set>)
if(MSVC)
  target_compile_options(cx PRIVATE /W4 /utf-8)
else()
  target_compile_options(cx PRIVATE -Wall -Wextra -Wpedantic)
endif()
if(MINGW)
  # Dynamic import libraries keep the development and redistributable SDK identical.
  target_compile_options(cx PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-Wa,-mbig-obj>)
endif()
file(COPY examples/ DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/examples"
     PATTERN ".cx" EXCLUDE PATTERN "cx.lock" EXCLUDE PATTERN "target" EXCLUDE)
include(CTest)
if(BUILD_TESTING)
  find_package(Python3 COMPONENTS Interpreter)
  if(Python3_Interpreter_FOUND AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    add_test(NAME cx.core COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/core_api.py"
             --cxx "${CMAKE_CXX_COMPILER}" --cx "$<TARGET_FILE:cx>")
  endif()
  if(Python3_Interpreter_FOUND AND WIN32)
    add_test(NAME cx.win COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/windows.py"
      "$<TARGET_FILE:cx>" "${CMAKE_CURRENT_BINARY_DIR}/test runs")
  elseif(Python3_Interpreter_FOUND)
    add_test(NAME cx.e2e COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/e2e.py"
      "$<TARGET_FILE:cx>" "${CMAKE_CURRENT_BINARY_DIR}/test runs")
  endif()
endif()

option(CX_FORMAL_TESTS "Register local Lean/Lake and CXC tests with CTest" OFF)
if(BUILD_TESTING AND CX_FORMAL_TESTS)
  find_package(Python3 3.11 REQUIRED COMPONENTS Interpreter)
  set(lean_home "$ENV{CX_LEAN_HOME}")
  if(NOT lean_home AND DEFINED ENV{CX_LEAN})
    get_filename_component(lean_bin "$ENV{CX_LEAN}" DIRECTORY)
    get_filename_component(lean_home "${lean_bin}" DIRECTORY)
  endif()
  if(NOT lean_home)
    message(FATAL_ERROR "CX_FORMAL_TESTS needs CX_LEAN_HOME or CX_LEAN")
  endif()
  get_filename_component(lean_home "${lean_home}" ABSOLUTE)
  set(lean "${lean_home}/bin/lean${CMAKE_EXECUTABLE_SUFFIX}")
  set(lake "${lean_home}/bin/lake${CMAKE_EXECUTABLE_SUFFIX}")
  set(cxc "${CMAKE_BINARY_DIR}/lib/cxc/bin/cxc${CMAKE_EXECUTABLE_SUFFIX}")
  if(NOT "$ENV{CX_CXC}" STREQUAL "")
    get_filename_component(cxc "$ENV{CX_CXC}" ABSOLUTE)
  endif()
  foreach(tool IN ITEMS "${lean}" "${lake}" "${cxc}")
    if(NOT EXISTS "${tool}" OR IS_DIRECTORY "${tool}")
      message(FATAL_ERROR "Missing formal test tool ${tool}. Set CX_LEAN_HOME and CX_CXC.")
    endif()
  endforeach()
  foreach(suite IN ITEMS formal formal_kernel formal_project formal_transform
                         formal_extract formal_search formal_source formal_pair formal_review)
    set(args)
    if(suite STREQUAL "formal_transform")
      list(APPEND args --cxc "${cxc}" --lean "${lean}" --lake "${lake}")
    endif()
    add_test(NAME "cx.${suite}" COMMAND "${Python3_EXECUTABLE}" -B -X utf8
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/${suite}.py" ${args})
    set_tests_properties("cx.${suite}" PROPERTIES LABELS formal RUN_SERIAL TRUE
      ENVIRONMENT "CX=$<TARGET_FILE:cx>;CX_FORMAL_PYTHON=${Python3_EXECUTABLE};CX_LEAN_HOME=${lean_home};CX_LEAN=${lean};CX_CXC=${cxc}")
  endforeach()
endif()

install(TARGETS cx RUNTIME DESTINATION bin COMPONENT Runtime)
install(PROGRAMS "${CX_WORKER}" DESTINATION bin COMPONENT Runtime)
install(DIRECTORY support schema cx-index examples
        DESTINATION . COMPONENT Runtime
        REGEX "/support/formal(/|$)" EXCLUDE
        PATTERN "__pycache__" EXCLUDE PATTERN "*.pyc" EXCLUDE
        PATTERN ".cx" EXCLUDE PATTERN ".cx-index.lock" EXCLUDE PATTERN "cx.lock" EXCLUDE)
install(FILES ${CX_FORMAL_SOURCES} DESTINATION support/formal COMPONENT Runtime)
install(DIRECTORY third_party/licenses DESTINATION third_party COMPONENT Runtime)
install(FILES third_party/include/nlohmann/json.hpp DESTINATION third_party/include/nlohmann COMPONENT Runtime)
