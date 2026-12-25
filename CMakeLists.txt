cmake_minimum_required(VERSION 3.24)
project(cx VERSION 0.1.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED YES)
set(CMAKE_CXX_EXTENSIONS NO)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
option(CX_JSON_CONTRACT_TEST "Register compilation-based JSON interface integration tests" OFF)
include(cmake/CXCoreFS.cmake)
set(CX_MODEL_CAPNP_BUILD_ARTIFACTS ON)
include(cmake/CXModelCapnp.cmake)
include(cmake/CXCoreApps.cmake)
include(cmake/CXIPC.cmake)
include(cmake/CXCoreRegex.cmake)
include(cmake/CXCoreNetwork.cmake)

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
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/cx-index/index.json")
  configure_file(cx-index/index.json cx-index/index.json COPYONLY)
  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/cx-index/sources")
    file(COPY cx-index/sources DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/cx-index")
  endif()
endif()
configure_file(third_party/include/nlohmann/json.hpp third_party/include/nlohmann/json.hpp COPYONLY)
add_executable(cx src/main.cpp src/arguments.cpp src/config.cpp src/manifest.cpp src/toml.cpp src/manifest_parse.cpp src/system.cpp src/system_primitives.cpp src/path_conversion.cpp src/child.cpp src/codec.cpp src/digest.cpp src/project.cpp src/project_machine.cpp src/plan.cpp src/build.cpp src/module_cache.cpp src/link.cpp src/cuda.cpp src/wasm.cpp src/cross.cpp src/commands.cpp src/compile_device.cpp src/catalog.cpp src/package_registry.cpp src/windows_catalog.cpp src/winget.cpp src/chocolatey.cpp src/scoop.cpp src/conan.cpp src/conan_recipe.cpp src/conan_version.cpp src/index.cpp src/dependencies.cpp src/cache.cpp src/environment.cpp src/features.cpp src/distribution.cpp src/runner.cpp src/scenario.cpp src/review.cpp src/developer.cpp src/lint.cpp src/migrate.cpp src/migration_ir.cpp src/cmake_syntax.cpp src/cmake_eval.cpp src/cmake_values.cpp src/cmake_files.cpp src/cmake_run.cpp src/cmake_match.cpp src/cmake_targets.cpp src/cmake_lower.cpp src/cmake_project.cpp src/ninja_frontend.cpp src/ninja_lower.cpp src/export.cpp src/migration_reference.cpp src/transition.cpp src/inputs.cpp src/native.cpp src/analysis.cpp src/resolutions.cpp src/service.cpp src/sdk.cpp src/safety.cpp src/strict.cpp src/ast.cpp src/doc.cpp src/trace.cpp src/ci.cpp src/tune.cpp src/snapshot.cpp src/preview.cpp src/output.cpp src/explain.cpp src/audit.cpp src/planning.cpp src/remote.cpp src/source_archive.cpp src/registry_git.cpp src/registry.cpp src/upstream.cpp src/recipe.cpp src/source_patch.cpp src/materialize.cpp src/registry_build.cpp src/vendor.cpp src/boundary.cpp)
find_package(Threads REQUIRED)
include(cmake/CXLogging.cmake)
include(cmake/CXTest.cmake)
include(cmake/CXAPI.cmake)
target_link_libraries(cx PRIVATE CX::API)
if(TARGET CX::APIWorkerControl)
  target_sources(cx PRIVATE src/native_api_worker_launch.cpp)
  target_compile_definitions(cx PRIVATE CX_HAS_API_WORKER_CONTROL=1)
  target_link_libraries(cx PRIVATE CX::APIWorkerControl)
endif()
add_library(cxrt STATIC src/runtime/cxrt.cpp)
add_library(cxabi STATIC src/runtime/cxabi.cpp)
target_compile_definitions(cxrt PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
if(WIN32)
  target_compile_definitions(cxrt PRIVATE _WIN32_WINNT=0x0A00 WINVER=0x0A00)
endif()
target_link_libraries(cxrt PRIVATE Threads::Threads)
target_link_libraries(cxabi PRIVATE cxrt)
target_link_libraries(cx PRIVATE cxabi)
target_sources(cx PRIVATE src/cppfront.cpp src/cpp2.cpp src/cx_test_runner.cpp src/native_api.cpp src/native_api_service.cpp src/native_api_worker_inputs.cpp src/msvc_test.cpp)
target_sources(cx PRIVATE src/diagnostic.cpp src/diagnostic_facts.cpp src/diagnostic_rules.cpp src/diagnostic_view.cpp)
target_sources(cx PRIVATE src/doc_reference.cpp src/doc_declarations.cpp src/doc_standard.cpp)
include(cmake/CXCatalog.cmake)
include(cmake/CXCps.cmake)
include(cmake/CXPatterns.cmake)
include(cmake/CXBackends.cmake)
include(cmake/CXOwnTools.cmake)
include(cmake/CXAnalyzer.cmake)
include(cmake/CXCapnpSchema.cmake)
include(cmake/CXGPUI.cmake)
include(cmake/CXTensor.cmake)
target_sources(cx PRIVATE src/msvc_std_module.cpp src/msvc_header_units.cpp src/cxdbg_line_table.cpp src/editor_tsp_import.cpp src/editor_include_graph.cpp src/editor_symbol_rename.cpp src/editor_code_lens.cpp src/editor_structure_ranges.cpp)
include(cmake/CXConsumers.cmake)
include(cmake/CXNativeWorkflow.cmake)
target_sources(cx PRIVATE src/interactive.cpp src/interactive_source.cpp src/interpreter_command.cpp src/interpreter_run.cpp src/interpreter_cpp2.cpp src/programs.cpp)
target_sources(cx PRIVATE src/locked_sources.cpp)
target_sources(cx PRIVATE src/evidence_scope.cpp src/review_scenarios.cpp src/review_dependencies.cpp src/feedback.cpp)
target_include_directories(cx SYSTEM PRIVATE third_party/include)
target_sources(cx PRIVATE src/xmake_syntax.cpp src/xmake_eval.cpp src/xmake_project.cpp src/xmake_files.cpp src/xmake_lower.cpp)
target_sources(cx PRIVATE src/homebrew.cpp src/homebrew_tap.cpp)
target_sources(cx PRIVATE src/conda.cpp src/conda_version.cpp src/conda_archive.cpp)
target_sources(cx PRIVATE src/cmake_presets.cpp)
target_sources(cx PRIVATE src/migration_install.cpp)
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
  target_sources(cx PRIVATE "${CX_WIN_RESOURCE}" src/windows.cpp src/windows_filesystem.cpp)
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
include(cmake/CXFeatureUnitTests.cmake)
include(cmake/CXAdditionalUnitTests.cmake)
include(cmake/CXIndexLocalAPI.cmake)
set(CX_CPP2_CXC_ROOT "" CACHE PATH "Complete host CXC SDK with its built-in Cpp2 frontend for integration tests")
if(BUILD_TESTING)
  add_executable(cx-core-regex-test tests/core_regex.cpp)
  target_link_libraries(cx-core-regex-test PRIVATE CX::CoreRegex)
  add_test(NAME cx.core-regex COMMAND cx-core-regex-test)
  set_tests_properties(cx.core-regex PROPERTIES LABELS "core;regex;unit")
  add_executable(cx-dispatch-result-test tests/dispatch_result.cpp)
  target_include_directories(cx-dispatch-result-test PRIVATE src)
  target_link_libraries(cx-dispatch-result-test PRIVATE cxrt)
  add_test(NAME cx.dispatch-result COMMAND cx-dispatch-result-test)
  set_tests_properties(cx.dispatch-result PROPERTIES LABELS "runtime;unit")
  foreach(CX_CORE_FOCUSED IN ITEMS error_format path stream memory_stream transfer read write file static_vec ring array_utf8)
    string(REPLACE "_" "-" CX_CORE_FOCUSED_NAME "${CX_CORE_FOCUSED}")
    add_executable("cx-core-${CX_CORE_FOCUSED_NAME}-test" "tests/core_${CX_CORE_FOCUSED}.cpp")
    target_include_directories("cx-core-${CX_CORE_FOCUSED_NAME}-test" PRIVATE support)
    add_test(NAME "cx.core-${CX_CORE_FOCUSED_NAME}" COMMAND "cx-core-${CX_CORE_FOCUSED_NAME}-test")
    set_tests_properties("cx.core-${CX_CORE_FOCUSED_NAME}" PROPERTIES LABELS "core")
  endforeach()
    add_executable(cx-core-file-identity-test tests/core_file_identity.cpp
      support/cx/fs/file_identity.cpp)
    target_include_directories(cx-core-file-identity-test PRIVATE support)
    add_test(NAME cx.core-file-identity COMMAND cx-core-file-identity-test)
    set_tests_properties(cx.core-file-identity PROPERTIES LABELS "core;filesystem")
    add_executable(cx-core-model-test tests/core_model.cpp)
    target_include_directories(cx-core-model-test PRIVATE support
      cx-index/sources/cx-model-0-2-0/src)
    add_test(NAME cx.core-model COMMAND cx-core-model-test)
    set_tests_properties(cx.core-model PROPERTIES LABELS "core;model")
  add_executable(cx-core-owned-text-test tests/core_owned_text.cpp)
  target_include_directories(cx-core-owned-text-test PRIVATE support)
  add_test(NAME cx.core-owned-text COMMAND cx-core-owned-text-test)
  set_tests_properties(cx.core-owned-text PROPERTIES LABELS "core")
  add_executable(cx-core-buffer-test tests/core_buffer.cpp)
  target_include_directories(cx-core-buffer-test PRIVATE support)
  add_test(NAME cx.core-buffer COMMAND cx-core-buffer-test)
  set_tests_properties(cx.core-buffer PROPERTIES LABELS "core")
  add_executable(cx-codec-test tests/codec.cpp src/codec.cpp src/digest.cpp)
  target_include_directories(cx-codec-test PRIVATE src)
  target_include_directories(cx-codec-test SYSTEM PRIVATE third_party/include)
  if(WIN32)
    target_link_libraries(cx-codec-test PRIVATE bcrypt)
  else()
    target_link_libraries(cx-codec-test PRIVATE OpenSSL::Crypto)
  endif()
  add_executable(cx-host-runtime-test tests/host_runtime.cpp tests/host_abi.c)
  target_link_libraries(cx-host-runtime-test PRIVATE cxabi cxrt)
  target_include_directories(cx-host-runtime-test PRIVATE src)
  add_test(NAME cx.host-runtime COMMAND cx-host-runtime-test)
  find_package(Python3 COMPONENTS Interpreter)
  if(Python3_Interpreter_FOUND)
    add_test(NAME cx.self-host-cpp2 COMMAND "${Python3_EXECUTABLE}" -I
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/self_host_cpp2.py")
    set_tests_properties(cx.self-host-cpp2 PROPERTIES TIMEOUT 180 LABELS "bootstrap;maintainer")
    add_test(NAME cx.arguments COMMAND "${Python3_EXECUTABLE}" -I
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/arguments.py" --cx "$<TARGET_FILE:cx>"
      --work "${CMAKE_CURRENT_BINARY_DIR}")
    set_tests_properties(cx.arguments PROPERTIES TIMEOUT 180 LABELS "cli;json")
    foreach(case IN ITEMS cli_paths_cli cli_manifest_cli cli_help_ownership)
      add_test(NAME cx.${case} COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/${case}.py" --cx "$<TARGET_FILE:cx>"
        --work "${CMAKE_CURRENT_BINARY_DIR}")
      set_tests_properties(cx.${case} PROPERTIES TIMEOUT 300 LABELS "cli;canonical")
    endforeach()
    add_executable(cx-tu-invalidation-test tests/tu_invalidation.cpp)
    target_compile_features(cx-tu-invalidation-test PRIVATE cxx_std_23)
    target_include_directories(cx-tu-invalidation-test PRIVATE third_party/include)
    if(MSVC)
      target_compile_options(cx-tu-invalidation-test PRIVATE /UNDEBUG)
    else()
      target_compile_options(cx-tu-invalidation-test PRIVATE -UNDEBUG)
    endif()
    add_test(NAME cx.tu-invalidation COMMAND cx-tu-invalidation-test)
    add_test(NAME cx.package-schema COMMAND "${Python3_EXECUTABLE}" -I
      "${CMAKE_CURRENT_SOURCE_DIR}/tools/package_schema.py")
    execute_process(COMMAND "${Python3_EXECUTABLE}" -I -c "import jsonschema"
      RESULT_VARIABLE CX_JSONSCHEMA_STATUS OUTPUT_QUIET ERROR_QUIET)
    if(CX_JSONSCHEMA_STATUS EQUAL 0)
      add_test(NAME cx.cache-contract COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/cache_contract.py" --cx "$<TARGET_FILE:cx>"
        --tmp "${CMAKE_CURRENT_BINARY_DIR}"
        --out "${CMAKE_CURRENT_BINARY_DIR}/cache-contract.json")
      set_tests_properties(cx.cache-contract PROPERTIES TIMEOUT 120 LABELS "cli;json;cache")
      add_test(NAME cx.index-edit-contract COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/index_edit_contract.py" --cx "$<TARGET_FILE:cx>"
        --tmp "${CMAKE_CURRENT_BINARY_DIR}"
        --out "${CMAKE_CURRENT_BINARY_DIR}/index-edit-contract.json")
      set_tests_properties(cx.index-edit-contract PROPERTIES TIMEOUT 120 LABELS "cli;json;registry")
      add_test(NAME cx.upstream-catalog COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/upstream_catalog.py"
        --tmp "${CMAKE_CURRENT_BINARY_DIR}/upstream catalog tests"
        --out "${CMAKE_CURRENT_BINARY_DIR}/upstream-catalog-tests.json")
      set_tests_properties(cx.upstream-catalog PROPERTIES TIMEOUT 300 LABELS "registry;json;maintainer")
      add_test(NAME cx.registry-contract COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/registry_contract.py"
        --cx "$<TARGET_FILE:cx>" --tmp "${CMAKE_CURRENT_BINARY_DIR}/test runs")
      set_tests_properties(cx.registry-contract PROPERTIES TIMEOUT 300 LABELS "registry;json")
    else()
      message(STATUS "JSON contract tests require jsonschema in the selected Python interpreter")
    endif()
    set(CX_CONTEXT_VALIDATE)
    if(CX_JSONSCHEMA_STATUS EQUAL 0)
      set(CX_CONTEXT_VALIDATE --validate)
    endif()
    add_test(NAME cx.analysis-context COMMAND "${Python3_EXECUTABLE}" -I
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/analysis_context.py" --cx "$<TARGET_FILE:cx>"
      ${CX_CONTEXT_VALIDATE})
    set_tests_properties(cx.analysis-context PROPERTIES TIMEOUT 600 LABELS "semantic;json")
    if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux")
      add_test(NAME cx.analysis-source-binding COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/analysis_source_binding.py" --cx "$<TARGET_FILE:cx>"
        ${CX_CONTEXT_VALIDATE})
      set_tests_properties(cx.analysis-source-binding PROPERTIES TIMEOUT 600 LABELS "semantic;json")
      foreach(CX_INPUT_TEST IN ITEMS analysis_headers analysis_native_inputs)
        string(REPLACE "_" "-" CX_INPUT_TEST_NAME "${CX_INPUT_TEST}")
        add_test(NAME "cx.${CX_INPUT_TEST_NAME}" COMMAND "${Python3_EXECUTABLE}" -I
          "${CMAKE_CURRENT_SOURCE_DIR}/tests/${CX_INPUT_TEST}.py" --cx "$<TARGET_FILE:cx>"
          --clang "${CX_CLANGXX}" ${CX_CONTEXT_VALIDATE})
        set_tests_properties("cx.${CX_INPUT_TEST_NAME}" PROPERTIES TIMEOUT 900 LABELS "semantic;json")
      endforeach()
      find_program(CX_CLANG_TIDY NAMES clang-tidy)
      set(CX_LINT_LEGACY_CX "" CACHE FILEPATH "Optional legacy CX binary for real clang-tidy path regression")
      if(CX_CLANG_TIDY)
        set(CX_LINT_LEGACY_ARGS)
        if(CX_LINT_LEGACY_CX)
          list(APPEND CX_LINT_LEGACY_ARGS --old-cx "${CX_LINT_LEGACY_CX}")
        endif()
        add_test(NAME cx.lint-paths COMMAND "${Python3_EXECUTABLE}" -I
          "${CMAKE_CURRENT_SOURCE_DIR}/tests/lint_paths.py" --cx "$<TARGET_FILE:cx>"
          --clang "${CX_CLANGXX}" --tidy "${CX_CLANG_TIDY}"
          ${CX_LINT_LEGACY_ARGS} ${CX_CONTEXT_VALIDATE})
        set_tests_properties(cx.lint-paths PROPERTIES TIMEOUT 900 LABELS "lint;json")
      endif()
      set(CX_SEMANTIC_LEGACY_CX "" CACHE FILEPATH "Legacy CX binary for natural semantic cache upgrade regression")
      if(CX_SEMANTIC_LEGACY_CX)
        add_test(NAME cx.analysis-headers-upgrade COMMAND "${Python3_EXECUTABLE}" -I
          "${CMAKE_CURRENT_SOURCE_DIR}/tests/analysis_headers_upgrade.py" --cx "$<TARGET_FILE:cx>"
          --poison-with "${CX_SEMANTIC_LEGACY_CX}" --clang "${CX_CLANGXX}" ${CX_CONTEXT_VALIDATE})
        set_tests_properties(cx.analysis-headers-upgrade PROPERTIES TIMEOUT 900 LABELS "semantic;json")
      endif()
      if(CX_CPP2_CXC_ROOT)
        foreach(CX_REPLAY_TEST IN ITEMS cpp2_index_replay cpp2_cached_inputs cpp2_preexisting_shadow)
          string(REPLACE "_" "-" CX_REPLAY_TEST_NAME "${CX_REPLAY_TEST}")
          add_test(NAME "cx.${CX_REPLAY_TEST_NAME}" COMMAND "${Python3_EXECUTABLE}" -I
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/${CX_REPLAY_TEST}.py" --cx "$<TARGET_FILE:cx>"
            --cxc "${CX_CPP2_CXC_ROOT}/bin/cxc${CMAKE_EXECUTABLE_SUFFIX}" --cxc-root "${CX_CPP2_CXC_ROOT}"
            --clang "${CX_CLANGXX}" ${CX_CONTEXT_VALIDATE})
          set_tests_properties("cx.${CX_REPLAY_TEST_NAME}" PROPERTIES TIMEOUT 1800 LABELS "semantic;cpp2;json")
        endforeach()
      endif()
    endif()
    set(CX_HANDOFF_CXC "" CACHE FILEPATH "Fixed Linux CXC backend for scenario handoff regression")
    if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux" AND CX_HANDOFF_CXC)
      add_test(NAME cx.scenario-handoff COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/scenario_handoff.py" --cx "$<TARGET_FILE:cx>"
        --cxc "${CX_HANDOFF_CXC}" ${CX_CONTEXT_VALIDATE})
      set_tests_properties(cx.scenario-handoff PROPERTIES TIMEOUT 900 LABELS "scenario;json")
    endif()
    if(CX_JSON_CONTRACT_TEST)
      add_test(NAME cx.json-contract COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/json_contract.py" --cx "$<TARGET_FILE:cx>"
        --tmp "${CMAKE_CURRENT_BINARY_DIR}/test runs"
        --out "${CMAKE_CURRENT_BINARY_DIR}/json-contract-results.json")
      set_tests_properties(cx.json-contract PROPERTIES TIMEOUT 1800 RUN_SERIAL TRUE
        LABELS "integration;json")
    endif()
    if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux")
      add_test(NAME cx.core-native-linker-names COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/tests/core_native_linker_names.py")
    endif()
    if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux" OR WIN32)
      add_test(NAME cx.core-inventory COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/tests/core_inventory.py")
      add_test(NAME cx.application-inventory COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/tests/application_sdk.py")
    endif()
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/docs/design-coverage.zh.md")
      add_test(NAME cx.design-coverage COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/tests/design_coverage.py"
        --cx "$<TARGET_FILE:cx>")
    endif()
    add_test(NAME cx.tensor-ggml-native-source COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/tests/tensor_ggml_native_source.py")
    add_test(NAME cx.resources COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/tests/resources.py"
      --cx "$<TARGET_FILE:cx>" --tmp "${CMAKE_CURRENT_BINARY_DIR}/test runs")
    add_test(NAME cx.feedback COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/tests/feedback.py"
      --cx "$<TARGET_FILE:cx>" --tmp "${CMAKE_CURRENT_BINARY_DIR}/test runs")
    set(CX_LEAN "" CACHE FILEPATH "Lean 4 executable for optional formal checks")
    if(CX_LEAN AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/formal/build/Feedback.lean")
      add_test(NAME cx.feedback-formal COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/tests/feedback_formal.py"
        --cx "$<TARGET_FILE:cx>" --lean "${CX_LEAN}" --tmp "${CMAKE_CURRENT_BINARY_DIR}/test runs")
    endif()
    add_test(NAME cx.dependency-trials COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/tests/dependency_trials.py"
      --cx "$<TARGET_FILE:cx>" --tmp "${CMAKE_CURRENT_BINARY_DIR}/test runs")
    add_test(NAME cx.review-scenarios COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/tests/review_scenarios.py"
      --cx "$<TARGET_FILE:cx>" --tmp "${CMAKE_CURRENT_BINARY_DIR}/test runs")
    add_test(NAME cx.evidence-scope COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/tests/evidence_scope.py"
      --cx "$<TARGET_FILE:cx>" --tmp "${CMAKE_CURRENT_BINARY_DIR}/test runs")
    add_test(NAME cx.locked-sources COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/tests/locked_sources.py"
      --cx "$<TARGET_FILE:cx>" --tmp "${CMAKE_CURRENT_BINARY_DIR}/test runs")
    add_test(NAME cx.input-reuse COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/tests/input_reuse.py"
      --cx "$<TARGET_FILE:cx>" --tmp "${CMAKE_CURRENT_BINARY_DIR}/test runs")
    add_test(NAME cx.test-selection COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_selection.py"
      --cx "$<TARGET_FILE:cx>" --tmp "${CMAKE_CURRENT_BINARY_DIR}/test runs")
    add_test(NAME cx.programs COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/tests/programs.py"
      --cx "$<TARGET_FILE:cx>" --tmp "${CMAKE_CURRENT_BINARY_DIR}/test runs")
    add_test(NAME cx.consumer-modes COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/tests/consumer_modes.py"
      --cx "$<TARGET_FILE:cx>" --tmp "${CMAKE_CURRENT_BINARY_DIR}/test runs")
    add_test(NAME cx.model COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/tests/model.py"
      --cx "$<TARGET_FILE:cx>" --tmp "${CMAKE_CURRENT_BINARY_DIR}/test runs")
    add_test(NAME cx.native-snapshot COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/tests/native_snapshot.py"
      --cx "$<TARGET_FILE:cx>" --tmp "${CMAKE_CURRENT_BINARY_DIR}/test runs")
    add_test(NAME cx.roadmap COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/tests/roadmap.py")
    add_test(NAME cx.interactive COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/tests/interactive.py"
      --cx "$<TARGET_FILE:cx>" --tmp "${CMAKE_CURRENT_BINARY_DIR}/test runs")
    add_test(NAME cx.conda-forge COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/conda_forge.py"
      --cx "$<TARGET_FILE:cx>" --tmp "${CMAKE_CURRENT_BINARY_DIR}/test runs")
    add_test(NAME cx.homebrew COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/homebrew.py"
      --cx "$<TARGET_FILE:cx>" --tmp "${CMAKE_CURRENT_BINARY_DIR}/test runs")
    add_test(NAME cx.windows-catalog COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/tests/windows_catalog.py"
      --cx "$<TARGET_FILE:cx>" --tmp "${CMAKE_CURRENT_BINARY_DIR}/test runs" --validate)
  endif()
  if(Python3_Interpreter_FOUND)
    set(CX_DIAGNOSTIC_CPP2_ARGS)
    if(CX_CPP2_CXC_ROOT)
      list(APPEND CX_DIAGNOSTIC_CPP2_ARGS --cxc-root "${CX_CPP2_CXC_ROOT}")
    endif()
    add_test(NAME cx.doc-reference COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/doc_reference.py"
      --cx "$<TARGET_FILE:cx>" --tmp "${CMAKE_CURRENT_BINARY_DIR}/test runs")
    add_test(NAME cx.diagnostics COMMAND "${Python3_EXECUTABLE}" -I
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/diagnostics.py" --cx "$<TARGET_FILE:cx>"
      --tmp "${CMAKE_CURRENT_BINARY_DIR}/test runs" ${CX_DIAGNOSTIC_CPP2_ARGS})
  endif()
  if(Python3_Interpreter_FOUND AND CX_CPP2_CXC_ROOT)
    add_test(NAME cx.cppfront COMMAND "${Python3_EXECUTABLE}" -I
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/cppfront.py" --cx "$<TARGET_FILE:cx>"
      --root "${CX_CPP2_CXC_ROOT}" --work "${CMAKE_CURRENT_BINARY_DIR}/cppfront tests")
    add_test(NAME cx.cppfront-interop COMMAND "${Python3_EXECUTABLE}" -I
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/cppfront_interop.py" --cx "$<TARGET_FILE:cx>"
      --root "${CX_CPP2_CXC_ROOT}" --work "${CMAKE_CURRENT_BINARY_DIR}/cppfront tests"
      --interop-only)
    add_test(NAME cx.cppfront-modules COMMAND "${Python3_EXECUTABLE}" -I
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/cppfront_modules.py" --cx "$<TARGET_FILE:cx>"
      --root "${CX_CPP2_CXC_ROOT}" --work "${CMAKE_CURRENT_BINARY_DIR}/cppfront tests")
    add_test(NAME cx.cppfront-ownership COMMAND "${Python3_EXECUTABLE}" -I
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/cppfront_ownership.py" --cx "$<TARGET_FILE:cx>"
      --root "${CX_CPP2_CXC_ROOT}" --work "${CMAKE_CURRENT_BINARY_DIR}/cppfront tests")
    set_tests_properties(cx.cppfront-modules cx.cppfront-ownership PROPERTIES TIMEOUT 1200 RUN_SERIAL TRUE)
    if(CX_JSONSCHEMA_STATUS EQUAL 0)
      add_test(NAME cx.cppfront-schema COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/cppfront_schema.py" --cx "$<TARGET_FILE:cx>"
        --cxc-root "${CX_CPP2_CXC_ROOT}")
    endif()
    add_test(NAME cx.safety-default COMMAND "${Python3_EXECUTABLE}" -I
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/safety_default.py" --cx "$<TARGET_FILE:cx>"
      --cxc "${CX_CPP2_CXC_ROOT}/bin/cxc${CMAKE_EXECUTABLE_SUFFIX}"
      --tmp "${CMAKE_CURRENT_BINARY_DIR}/test runs" ${CX_CONTEXT_VALIDATE})
    set_tests_properties(cx.safety-default PROPERTIES TIMEOUT 300 LABELS "safety;json")
  endif()
  if(Python3_Interpreter_FOUND AND WIN32)
    add_test(NAME cx.win COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/windows.py"
      "$<TARGET_FILE:cx>" "${CMAKE_CURRENT_BINARY_DIR}/test runs")
  elseif(Python3_Interpreter_FOUND)
    add_test(NAME cx.e2e COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/e2e.py"
      "$<TARGET_FILE:cx>" "${CMAKE_CURRENT_BINARY_DIR}/test runs")
  endif()
endif()

install(TARGETS cx RUNTIME DESTINATION bin COMPONENT Runtime)
install(PROGRAMS "${CX_WORKER}" DESTINATION bin COMPONENT Runtime)
install(DIRECTORY support schema cx-index examples
        DESTINATION . COMPONENT Runtime
        PATTERN ".cx" EXCLUDE PATTERN ".cx-index.lock" EXCLUDE PATTERN "cx.lock" EXCLUDE)
install(DIRECTORY third_party/licenses DESTINATION third_party COMPONENT Runtime)
install(FILES third_party/include/nlohmann/json.hpp DESTINATION third_party/include/nlohmann COMPONENT Runtime)

# This delivery check runs without a compiler, SDK, bin/ or generated headers.
if(BUILD_TESTING AND Python3_Interpreter_FOUND)
  add_test(NAME cx.source-inputs COMMAND "${Python3_EXECUTABLE}" -I
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/source_check.py")
  add_test(NAME cx.cmake-presets COMMAND "${Python3_EXECUTABLE}" -I
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/migration.py" --cx "$<TARGET_FILE:cx>"
    --work "${CMAKE_CURRENT_BINARY_DIR}/test runs" --presets-only)
  add_test(NAME cx.migration-install COMMAND "${Python3_EXECUTABLE}" -I
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/migration_install.py" --cx "$<TARGET_FILE:cx>")
  if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux" AND NOT WIN32)
    add_test(NAME cx.migration-static COMMAND "${Python3_EXECUTABLE}" -I
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/migration.py" --cx "$<TARGET_FILE:cx>"
      --work "${CMAKE_CURRENT_BINARY_DIR}/test runs" --static-only ${CX_CONTEXT_VALIDATE})
    set_tests_properties(cx.migration-static PROPERTIES TIMEOUT 600 LABELS "migration;json")
    if(CX_CPP2_CXC_ROOT AND Python3_VERSION VERSION_GREATER_EQUAL "3.11")
      add_test(NAME cx.migration-test-tags-cli COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/migration_test_tags_cli.py"
        --cx "$<TARGET_FILE:cx>" --sdk "${CX_CPP2_CXC_ROOT}")
      set_tests_properties(cx.migration-test-tags-cli PROPERTIES TIMEOUT 450 LABELS "migration;json")
      add_test(NAME cx.migration-auxiliary-matrix-cli COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/migration_auxiliary_matrix_cli.py"
        --cx "$<TARGET_FILE:cx>" --sdk "${CX_CPP2_CXC_ROOT}")
      set_tests_properties(cx.migration-auxiliary-matrix-cli PROPERTIES TIMEOUT 450 LABELS "migration;json")
      add_test(NAME cx.migration-directory-trace-cli COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/migration_directory_trace_cli.py"
        --cx "$<TARGET_FILE:cx>" --sdk "${CX_CPP2_CXC_ROOT}")
      set_tests_properties(cx.migration-directory-trace-cli PROPERTIES TIMEOUT 180 LABELS "migration;json")
      add_test(NAME cx.migration-test-origin-matrix-cli COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/migration_test_origin_matrix_cli.py"
        --cx "$<TARGET_FILE:cx>" --sdk "${CX_CPP2_CXC_ROOT}")
      set_tests_properties(cx.migration-test-origin-matrix-cli PROPERTIES TIMEOUT 450 LABELS "migration;json")
      add_test(NAME cx.migration-ctest-label-append-cli COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/migration_ctest_label_append_cli.py"
        --cx "$<TARGET_FILE:cx>" --sdk "${CX_CPP2_CXC_ROOT}")
      set_tests_properties(cx.migration-ctest-label-append-cli PROPERTIES TIMEOUT 450 LABELS "migration;json")
      add_test(NAME cx.migration-ctest-expand-lists-cli COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/migration_ctest_expand_lists_cli.py"
        --cx "$<TARGET_FILE:cx>" --sdk "${CX_CPP2_CXC_ROOT}")
      set_tests_properties(cx.migration-ctest-expand-lists-cli PROPERTIES TIMEOUT 450 LABELS "migration;json")
      add_test(NAME cx.migration-target-dir-query-cli COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/migration_target_dir_query_cli.py"
        --cx "$<TARGET_FILE:cx>" --sdk "${CX_CPP2_CXC_ROOT}")
      set_tests_properties(cx.migration-target-dir-query-cli PROPERTIES TIMEOUT 450 LABELS "migration;json")
      add_test(NAME cx.migration-target-property-query-cli COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/migration_target_property_query_cli.py"
        --cx "$<TARGET_FILE:cx>" --sdk "${CX_CPP2_CXC_ROOT}")
      set_tests_properties(cx.migration-target-property-query-cli PROPERTIES TIMEOUT 450 LABELS "migration;json")
      add_test(NAME cx.migration-source-scalar-policy-cli COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/migration_source_scalar_policy_cli.py"
        --cx "$<TARGET_FILE:cx>" --sdk "${CX_CPP2_CXC_ROOT}")
      set_tests_properties(cx.migration-source-scalar-policy-cli PROPERTIES TIMEOUT 450 LABELS "migration;json")
      add_test(NAME cx.migration-cmake-path-cli COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/migration_cmake_path_cli.py"
        --cx "$<TARGET_FILE:cx>" --sdk "${CX_CPP2_CXC_ROOT}")
      set_tests_properties(cx.migration-cmake-path-cli PROPERTIES TIMEOUT 450 LABELS "migration;json")
      add_test(NAME cx.migration-file-size-cli COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/migration_file_size_cli.py"
        --cx "$<TARGET_FILE:cx>" --sdk "${CX_CPP2_CXC_ROOT}")
      set_tests_properties(cx.migration-file-size-cli PROPERTIES TIMEOUT 450 LABELS "migration;json")
      add_test(NAME cx.migration-cmake-path-get-cli COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/migration_cmake_path_get_cli.py"
        --cx "$<TARGET_FILE:cx>" --sdk "${CX_CPP2_CXC_ROOT}")
      set_tests_properties(cx.migration-cmake-path-get-cli PROPERTIES TIMEOUT 450 LABELS "migration;json")
      add_test(NAME cx.migration-parse-argv-cli COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/migration_parse_argv_cli.py"
        --cx "$<TARGET_FILE:cx>" --sdk "${CX_CPP2_CXC_ROOT}")
      set_tests_properties(cx.migration-parse-argv-cli PROPERTIES TIMEOUT 450 LABELS "migration;json")
      add_test(NAME cx.migration-directory-property-query-cli COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/migration_directory_property_query_cli.py"
        --cx "$<TARGET_FILE:cx>" --sdk "${CX_CPP2_CXC_ROOT}")
      set_tests_properties(cx.migration-directory-property-query-cli PROPERTIES TIMEOUT 450 LABELS "migration;json")
      add_test(NAME cx.migration-cache-property-query-cli COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/migration_cache_property_query_cli.py"
        --cx "$<TARGET_FILE:cx>" --sdk "${CX_CPP2_CXC_ROOT}")
      set_tests_properties(cx.migration-cache-property-query-cli PROPERTIES TIMEOUT 450 LABELS "migration;json")
      add_test(NAME cx.migration-if-test-cli COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/migration_if_test_cli.py"
        --cx "$<TARGET_FILE:cx>" --sdk "${CX_CPP2_CXC_ROOT}")
      set_tests_properties(cx.migration-if-test-cli PROPERTIES TIMEOUT 450 LABELS "migration;json")
      add_test(NAME cx.migration-if-custom-target-cli COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/migration_if_custom_target_cli.py"
        --cx "$<TARGET_FILE:cx>" --sdk "${CX_CPP2_CXC_ROOT}")
      set_tests_properties(cx.migration-if-custom-target-cli PROPERTIES TIMEOUT 450 LABELS "migration;json")
      add_test(NAME cx.migration-directory-tests-cli COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/migration_directory_tests_cli.py"
        --cx "$<TARGET_FILE:cx>" --sdk "${CX_CPP2_CXC_ROOT}")
      set_tests_properties(cx.migration-directory-tests-cli PROPERTIES TIMEOUT 450 LABELS "migration;json")
      add_test(NAME cx.migration-directory-general-lists-cli COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/migration_directory_general_lists_cli.py"
        --cx "$<TARGET_FILE:cx>" --sdk "${CX_CPP2_CXC_ROOT}")
      set_tests_properties(cx.migration-directory-general-lists-cli PROPERTIES TIMEOUT 450 LABELS "migration;json")
      add_test(NAME cx.migration-directory-cache-names-cli COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/migration_directory_cache_names_cli.py"
        --cx "$<TARGET_FILE:cx>" --sdk "${CX_CPP2_CXC_ROOT}")
      set_tests_properties(cx.migration-directory-cache-names-cli PROPERTIES TIMEOUT 450 LABELS "migration;json")
      add_test(NAME cx.migration-get-test-property-cli COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/migration_get_test_property_cli.py"
        --cx "$<TARGET_FILE:cx>" --sdk "${CX_CPP2_CXC_ROOT}")
      set_tests_properties(cx.migration-get-test-property-cli PROPERTIES TIMEOUT 450 LABELS "migration;json")
      add_test(NAME cx.migration-general-test-property-cli COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/migration_general_test_property_cli.py"
        --cx "$<TARGET_FILE:cx>" --sdk "${CX_CPP2_CXC_ROOT}")
      set_tests_properties(cx.migration-general-test-property-cli PROPERTIES TIMEOUT 450 LABELS "migration;json")
      add_test(NAME cx.migration-variable-property-cli COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/migration_variable_property_cli.py"
        --cx "$<TARGET_FILE:cx>" --sdk "${CX_CPP2_CXC_ROOT}")
      set_tests_properties(cx.migration-variable-property-cli PROPERTIES TIMEOUT 450 LABELS "migration;json")
      add_test(NAME cx.migration-buildsystem-targets-cli COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/migration_buildsystem_targets_cli.py"
        --cx "$<TARGET_FILE:cx>" --sdk "${CX_CPP2_CXC_ROOT}")
      set_tests_properties(cx.migration-buildsystem-targets-cli PROPERTIES TIMEOUT 450 LABELS "migration;json")
      add_test(NAME cx.migration-subdirectories-cli COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/migration_subdirectories_cli.py"
        --cx "$<TARGET_FILE:cx>" --sdk "${CX_CPP2_CXC_ROOT}")
      set_tests_properties(cx.migration-subdirectories-cli PROPERTIES TIMEOUT 450 LABELS "migration;json")
      add_test(NAME cx.migration-imported-targets-cli COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/migration_imported_targets_cli.py"
        --cx "$<TARGET_FILE:cx>" --sdk "${CX_CPP2_CXC_ROOT}")
      set_tests_properties(cx.migration-imported-targets-cli PROPERTIES TIMEOUT 450 LABELS "migration;json")
      add_test(NAME cx.migration-cmake-include-before-cli COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/migration_cmake_include_before_cli.py"
        --cx "$<TARGET_FILE:cx>" --sdk "${CX_CPP2_CXC_ROOT}")
      set_tests_properties(cx.migration-cmake-include-before-cli PROPERTIES TIMEOUT 450 LABELS "migration;json")
      add_test(NAME cx.migration-cmake-raw-macro-cli COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/migration_cmake_raw_macro_cli.py"
        --cx "$<TARGET_FILE:cx>" --sdk "${CX_CPP2_CXC_ROOT}")
      set_tests_properties(cx.migration-cmake-raw-macro-cli PROPERTIES TIMEOUT 300 LABELS "migration;json")
      add_test(NAME cx.migration-cmake-source-includes-cli COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/migration_cmake_source_includes_cli.py"
        --cx "$<TARGET_FILE:cx>" --sdk "${CX_CPP2_CXC_ROOT}")
      set_tests_properties(cx.migration-cmake-source-includes-cli PROPERTIES TIMEOUT 300 LABELS "migration;json")
      add_test(NAME cx.migration-cmake-virtual-directory-cli COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/migration_cmake_virtual_directory_cli.py"
        --cx "$<TARGET_FILE:cx>" --sdk "${CX_CPP2_CXC_ROOT}")
      set_tests_properties(cx.migration-cmake-virtual-directory-cli PROPERTIES TIMEOUT 180 LABELS "migration;json")
      add_test(NAME cx.migration-cmake-current-includes-cli COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/migration_cmake_current_includes_cli.py"
        --cx "$<TARGET_FILE:cx>" --sdk "${CX_CPP2_CXC_ROOT}")
      set_tests_properties(cx.migration-cmake-current-includes-cli PROPERTIES TIMEOUT 450 LABELS "migration;json")
      add_test(NAME cx.migration-cmake-inline-configure-cli COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/migration_cmake_inline_configure_cli.py"
        --cx "$<TARGET_FILE:cx>" --sdk "${CX_CPP2_CXC_ROOT}")
      set_tests_properties(cx.migration-cmake-inline-configure-cli PROPERTIES TIMEOUT 450 LABELS "migration;json")
      add_test(NAME cx.migration-cmake-string-configure-cli COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/migration_cmake_inline_configure_cli.py"
        --cx "$<TARGET_FILE:cx>" --sdk "${CX_CPP2_CXC_ROOT}" --string-configure)
      set_tests_properties(cx.migration-cmake-string-configure-cli PROPERTIES TIMEOUT 450 LABELS "migration;json")
      add_test(NAME cx.migration-cmake-list-transform-cli COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/migration_cmake_list_transform_cli.py"
        --cx "$<TARGET_FILE:cx>" --sdk "${CX_CPP2_CXC_ROOT}")
      set_tests_properties(cx.migration-cmake-list-transform-cli PROPERTIES TIMEOUT 450 LABELS "migration;json")
      add_test(NAME cx.migration-cmake-list-sort-cli COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/migration_cmake_list_sort_cli.py"
        --cx "$<TARGET_FILE:cx>" --sdk "${CX_CPP2_CXC_ROOT}")
      set_tests_properties(cx.migration-cmake-list-sort-cli PROPERTIES TIMEOUT 450 LABELS "migration;json")
      add_test(NAME cx.migration-cmake-list-selector-cli COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/migration_cmake_list_selector_cli.py"
        --cx "$<TARGET_FILE:cx>" --sdk "${CX_CPP2_CXC_ROOT}")
      set_tests_properties(cx.migration-cmake-list-selector-cli PROPERTIES TIMEOUT 450 LABELS "migration;json")
      add_test(NAME cx.migration-cmake-list-regex-selector-cli COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/migration_cmake_list_regex_selector_cli.py"
        --cx "$<TARGET_FILE:cx>" --sdk "${CX_CPP2_CXC_ROOT}")
      set_tests_properties(cx.migration-cmake-list-regex-selector-cli PROPERTIES TIMEOUT 450 LABELS "migration;json")
      add_test(NAME cx.migration-cmake-genex-strip-cli COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/migration_cmake_genex_strip_cli.py"
        --cx "$<TARGET_FILE:cx>" --sdk "${CX_CPP2_CXC_ROOT}")
      set_tests_properties(cx.migration-cmake-genex-strip-cli PROPERTIES TIMEOUT 450 LABELS "migration;json")
      add_test(NAME cx.migration-cmake-list-replace-cli COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/migration_cmake_list_replace_cli.py"
        --cx "$<TARGET_FILE:cx>" --sdk "${CX_CPP2_CXC_ROOT}")
      set_tests_properties(cx.migration-cmake-list-replace-cli PROPERTIES TIMEOUT 450 LABELS "migration;json")
      add_test(NAME cx.migration-cmake-string-json-cli COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/migration_cmake_string_json_cli.py"
        --cx "$<TARGET_FILE:cx>" --sdk "${CX_CPP2_CXC_ROOT}")
      set_tests_properties(cx.migration-cmake-string-json-cli PROPERTIES TIMEOUT 450 LABELS "migration;json")
      add_test(NAME cx.migration-cmake-command-expand-lists-cli COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/migration_cmake_command_expand_lists_cli.py"
        --cx "$<TARGET_FILE:cx>" --sdk "${CX_CPP2_CXC_ROOT}")
      set_tests_properties(cx.migration-cmake-command-expand-lists-cli PROPERTIES TIMEOUT 600 LABELS "migration;json")
      add_test(NAME cx.migration-cmake-command-append-cli COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/migration_cmake_command_append_cli.py"
        --cx "$<TARGET_FILE:cx>" --sdk "${CX_CPP2_CXC_ROOT}")
      set_tests_properties(cx.migration-cmake-command-append-cli PROPERTIES TIMEOUT 900 LABELS "migration;json")
      add_test(NAME cx.migration-cmake-copy-file-cli COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/migration_cmake_copy_file_cli.py"
        --cx "$<TARGET_FILE:cx>" --sdk "${CX_CPP2_CXC_ROOT}")
      set_tests_properties(cx.migration-cmake-copy-file-cli PROPERTIES TIMEOUT 600 LABELS "migration;json")
      add_test(NAME cx.migration-cmake-file-generate-cli COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/migration_cmake_file_generate_cli.py"
        --cx "$<TARGET_FILE:cx>" --sdk "${CX_CPP2_CXC_ROOT}")
      set_tests_properties(cx.migration-cmake-file-generate-cli PROPERTIES TIMEOUT 900 LABELS "migration;json")
      add_test(NAME cx.migration-cmake-private-pch-cli COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/migration_cmake_private_pch_cli.py"
        --cx "$<TARGET_FILE:cx>" --sdk "${CX_CPP2_CXC_ROOT}")
      set_tests_properties(cx.migration-cmake-private-pch-cli PROPERTIES TIMEOUT 1200 LABELS "migration;json")
      add_test(NAME cx.migration-cmake-linker-wrapper-cli COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/migration_cmake_linker_wrapper_cli.py"
        --cx "$<TARGET_FILE:cx>" --sdk "${CX_CPP2_CXC_ROOT}")
      set_tests_properties(cx.migration-cmake-linker-wrapper-cli PROPERTIES TIMEOUT 900 LABELS "migration;json")
      add_test(NAME cx.migration-cmake-compile-shell-order-cli COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/migration_cmake_compile_shell_order_cli.py"
        --cx "$<TARGET_FILE:cx>" --sdk "${CX_CPP2_CXC_ROOT}")
      set_tests_properties(cx.migration-cmake-compile-shell-order-cli PROPERTIES TIMEOUT 600 LABELS "migration;json")
      add_test(NAME cx.migration-cmake-pch-policy-cli COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/migration_cmake_pch_policy_cli.py"
        --cx "$<TARGET_FILE:cx>" --sdk "${CX_CPP2_CXC_ROOT}")
      set_tests_properties(cx.migration-cmake-pch-policy-cli PROPERTIES TIMEOUT 1200 LABELS "migration;json")
      add_test(NAME cx.migration-redundant-order-cli COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/migration_redundant_order_cli.py"
        --cx "$<TARGET_FILE:cx>" --sdk "${CX_CPP2_CXC_ROOT}")
      set_tests_properties(cx.migration-redundant-order-cli PROPERTIES TIMEOUT 450 LABELS "migration;json")
    endif()
    if(CX_CPP2_CXC_ROOT)
      set(CX_MIGRATION_GENERATOR_ARGS --cx "$<TARGET_FILE:cx>"
        --cxc "${CX_CPP2_CXC_ROOT}/bin/cxc"
        --out "${CMAKE_CURRENT_BINARY_DIR}/migration-generators.json")
      if(CX_JSONSCHEMA_STATUS EQUAL 0)
        list(APPEND CX_MIGRATION_GENERATOR_ARGS --schema)
      endif()
      add_test(NAME cx.migration-generators COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/migration_generators.py" ${CX_MIGRATION_GENERATOR_ARGS})
      set_tests_properties(cx.migration-generators PROPERTIES TIMEOUT 300 LABELS "migration;json")
      set(CX_MIGRATION_HEADER_SET_ARGS --cx "$<TARGET_FILE:cx>"
        --cxc "${CX_CPP2_CXC_ROOT}/bin/cxc"
        --out "${CMAKE_CURRENT_BINARY_DIR}/migration-header-sets.json")
      if(CX_JSONSCHEMA_STATUS EQUAL 0)
        list(APPEND CX_MIGRATION_HEADER_SET_ARGS --schema)
      endif()
      add_test(NAME cx.migration-header-sets COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/migration_header_sets.py" ${CX_MIGRATION_HEADER_SET_ARGS})
      set_tests_properties(cx.migration-header-sets PROPERTIES TIMEOUT 300 LABELS "migration;json")
      set(CX_MIGRATION_MODULE_ARGS --cx "$<TARGET_FILE:cx>"
        --cxc "${CX_CPP2_CXC_ROOT}/bin/cxc"
        --out "${CMAKE_CURRENT_BINARY_DIR}/migration-modules.json")
      if(CX_JSONSCHEMA_STATUS EQUAL 0)
        list(APPEND CX_MIGRATION_MODULE_ARGS --schema)
      endif()
      add_test(NAME cx.migration-modules COMMAND "${Python3_EXECUTABLE}" -I
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/migration_modules.py" ${CX_MIGRATION_MODULE_ARGS})
      set_tests_properties(cx.migration-modules PROPERTIES TIMEOUT 300 LABELS "migration;json")
      find_program(CX_MODULE_LINK_STRACE strace)
      if(CX_MODULE_LINK_STRACE)
        set(CX_MODULE_LINK_ARGS --cx "$<TARGET_FILE:cx>"
          --cxc "${CX_CPP2_CXC_ROOT}/bin/cxc" --strace "${CX_MODULE_LINK_STRACE}"
          --out "${CMAKE_CURRENT_BINARY_DIR}/migration-module-links.json")
        if(CX_JSONSCHEMA_STATUS EQUAL 0)
          list(APPEND CX_MODULE_LINK_ARGS --schema)
        endif()
        add_test(NAME cx.migration-module-links COMMAND "${Python3_EXECUTABLE}" -I
          "${CMAKE_CURRENT_SOURCE_DIR}/tests/migration_module_links.py" ${CX_MODULE_LINK_ARGS})
        set_tests_properties(cx.migration-module-links PROPERTIES TIMEOUT 900 RUN_SERIAL TRUE LABELS "migration;json")
      endif()
    endif()
  endif()
  add_test(NAME cx.codec COMMAND "${Python3_EXECUTABLE}" -I
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/codec.py" "$<TARGET_FILE:cx-codec-test>"
    "${CMAKE_CURRENT_BINARY_DIR}/test runs")
  set(CX_CORE_BOUNDED_ARGS --clang "${CX_CLANGXX}"
    --work "${CMAKE_CURRENT_BINARY_DIR}/core-bounded-tests")
  if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    list(APPEND CX_CORE_BOUNDED_ARGS --gcc "${CMAKE_CXX_COMPILER}")
  endif()
  if(CX_CXC_SDK)
    list(APPEND CX_CORE_BOUNDED_ARGS --cx "$<TARGET_FILE:cx>")
    if(CX_JSONSCHEMA_STATUS EQUAL 0)
      list(APPEND CX_CORE_BOUNDED_ARGS --schema)
    endif()
  endif()
  add_test(NAME cx.core-bounded COMMAND "${Python3_EXECUTABLE}" -I
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/core_bounded.py" ${CX_CORE_BOUNDED_ARGS})
  set_tests_properties(cx.core-bounded PROPERTIES TIMEOUT 300 LABELS "core;safety")
  if(WIN32 AND CMAKE_HOST_SYSTEM_NAME STREQUAL "Windows" AND CX_CPP2_CXC_ROOT)
    set(CX_WINDOWS_LONG_PATH_ARGS --cx "$<TARGET_FILE:cx>"
      --cxc "${CX_CPP2_CXC_ROOT}/bin/cxc${CMAKE_EXECUTABLE_SUFFIX}"
      --max-build-root-chars 180
      --out "${CMAKE_CURRENT_BINARY_DIR}/windows-long-paths.json")
    if(CX_JSONSCHEMA_STATUS EQUAL 0)
      list(APPEND CX_WINDOWS_LONG_PATH_ARGS --schema)
    endif()
    add_test(NAME cx.windows-source-transfer COMMAND "${Python3_EXECUTABLE}" -I
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/windows_long_paths.py" ${CX_WINDOWS_LONG_PATH_ARGS})
    set_tests_properties(cx.windows-source-transfer PROPERTIES TIMEOUT 600 LABELS "windows;source;json")
    set(CX_WINDOWS_FS_ARGS --cx "$<TARGET_FILE:cx>"
      --cxc "${CX_CPP2_CXC_ROOT}/bin/cxc${CMAKE_EXECUTABLE_SUFFIX}"
      --out "${CMAKE_CURRENT_BINARY_DIR}/windows-filesystem.json")
    if(CX_JSONSCHEMA_STATUS EQUAL 0)
      list(APPEND CX_WINDOWS_FS_ARGS --schema)
    endif()
    add_test(NAME cx.windows-filesystem COMMAND "${Python3_EXECUTABLE}" -I
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/windows_filesystem.py" ${CX_WINDOWS_FS_ARGS})
    set_tests_properties(cx.windows-filesystem PROPERTIES TIMEOUT 360 LABELS "windows;source")
    set(CX_WINDOWS_LINK_PATH_ARGS --cx "$<TARGET_FILE:cx>"
      --cxc "${CX_CPP2_CXC_ROOT}/bin/cxc${CMAKE_EXECUTABLE_SUFFIX}"
      --out "${CMAKE_CURRENT_BINARY_DIR}/windows-link-paths.json")
    if(CX_JSONSCHEMA_STATUS EQUAL 0)
      list(APPEND CX_WINDOWS_LINK_PATH_ARGS --schema)
    endif()
    add_test(NAME cx.windows-link-paths COMMAND "${Python3_EXECUTABLE}" -I
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/windows_link_paths.py" ${CX_WINDOWS_LINK_PATH_ARGS})
    set_tests_properties(cx.windows-link-paths PROPERTIES TIMEOUT 600 LABELS "windows;link;json")
  endif()
endif()
