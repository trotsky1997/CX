# SPDX-License-Identifier: Apache-2.0
add_library(cx-gpui-values INTERFACE)
add_library(CX::GPUIValues ALIAS cx-gpui-values)
target_link_libraries(cx-gpui-values INTERFACE CX::Core Threads::Threads)

add_library(cx-gpui-image STATIC EXCLUDE_FROM_ALL support/cx/gpui/image_decode.cpp support/cx/gpui/asset_pack.cpp
  support/cx/gpui/asset_scene_resources.cpp support/cx/gpui/cpu_scene_rgba.cpp)
add_library(CX::GPUIImage ALIAS cx-gpui-image)
target_link_libraries(cx-gpui-image PUBLIC CX::GPUIValues)

add_library(cx-gpui-utilities STATIC EXCLUDE_FROM_ALL
  support/cx/gpui/file_browser.cpp support/cx/gpui/file_dialog_filter.cpp support/cx/gpui/slider.cpp support/cx/gpui/command_palette_element.cpp
  support/cx/gpui/reactive_table_model.cpp
  support/cx/gpui/accessibility_updates.cpp support/cx/gpui/action_keymap.cpp
  support/cx/gpui/asset_manifest.cpp support/cx/gpui/text_document_edits.cpp
  support/cx/gpui/variable_row_list.cpp support/cx/gpui/window_session_events.cpp
  support/cx/gpui/document_workspace.cpp
  support/cx/gpui/document_workspace_transaction.cpp
  support/cx/gpui/document_tabs_state.cpp
  support/cx/gpui/asset_theme.cpp
  support/cx/gpui/accessible_text_selection.cpp
  support/cx/gpui/workspace_document_search.cpp
  support/cx/gpui/workspace_document_search_element.cpp
  support/cx/gpui/document_outline.cpp
  support/cx/gpui/document_diagnostics.cpp
  support/cx/gpui/lsp_document_diagnostics.cpp
  support/cx/gpui/lsp_document_session.cpp
  support/cx/gpui/accessible_table_selection.cpp
  support/cx/gpui/document_search_navigation.cpp
  support/cx/gpui/document_edit_history.cpp
  support/cx/gpui/viewport_accessibility.cpp
  support/cx/gpui/window_geometry_state.cpp
  support/cx/gpui/document_focus_restore.cpp
  support/cx/gpui/tree_keyboard_navigation.cpp
  support/cx/gpui/popup_layout.cpp
  support/cx/gpui/table_filter_sort.cpp
  support/cx/gpui/accessibility_live_region.cpp)
add_library(CX::GPUIUtilities ALIAS cx-gpui-utilities)
target_link_libraries(cx-gpui-utilities PUBLIC CX::GPUIValues CX::GPUIImage CX::Model)

add_library(cx-gpui-async STATIC EXCLUDE_FROM_ALL support/cx/gpui/async_view_updates.cpp support/cx/gpui/file_dialog_flow.cpp)
add_library(CX::GPUIAsync ALIAS cx-gpui-async)
target_compile_features(cx-gpui-async PUBLIC cxx_std_23)
target_link_libraries(cx-gpui-async PUBLIC CX::GPUIUtilities)
add_library(cx-gpui-ipc STATIC EXCLUDE_FROM_ALL support/cx/gpui/ipc_notifications.cpp)
add_library(CX::GPUIIPC ALIAS cx-gpui-ipc)
target_link_libraries(cx-gpui-ipc PUBLIC CX::GPUIUtilities CX::IPC)
add_library(cx-gpui-logging STATIC EXCLUDE_FROM_ALL support/cx/gpui/logging.cpp support/cx/gpui/logging_view.cpp)
add_library(CX::GPUILogging ALIAS cx-gpui-logging)
target_link_libraries(cx-gpui-logging PUBLIC CX::GPUIValues CX::Logging)
install(TARGETS cx-gpui-async cx-gpui-ipc cx-gpui-logging ARCHIVE DESTINATION lib COMPONENT GPUI)
install(FILES support/cx/gpui_async.hpp support/cx/gpui_ipc.hpp support/cx/gpui_logging.hpp
  DESTINATION include/cx COMPONENT GPUI)
add_executable(cx-tensor-gpui-headless EXCLUDE_FROM_ALL examples/cx-tensor-gpui/headless.cpp)
target_link_libraries(cx-tensor-gpui-headless PRIVATE CX::GPUIUtilities CX::GPUILogging CX::TensorModel)

add_library(cx-gpui-model STATIC EXCLUDE_FROM_ALL
  support/cx/gpui/capnp_data_binding.cpp support/cx/gpui/capnp_settings_model.cpp)
add_library(CX::GPUIModel ALIAS cx-gpui-model)
target_compile_features(cx-gpui-model PUBLIC cxx_std_23)
target_link_libraries(cx-gpui-model PUBLIC CX::GPUIUtilities CX::GPUIImage CX::ModelCapnpSchema)
install(TARGETS cx-gpui-model ARCHIVE DESTINATION lib COMPONENT GPUIModel)
install(FILES support/cx/gpui_model.hpp DESTINATION include/cx COMPONENT GPUIModel)
install(FILES support/cx/gpui/capnp_data_binding.hpp support/cx/gpui/capnp_settings_model.hpp
  DESTINATION include/cx/gpui COMPONENT GPUIModel)
add_executable(cx-gpui-model-settings-example EXCLUDE_FROM_ALL examples/gpui-model-settings/headless.cpp)
target_link_libraries(cx-gpui-model-settings-example PRIVATE CX::GPUIModel)

add_executable(cx-gpui-tab-view-example EXCLUDE_FROM_ALL examples/gpui-tabs/main.cpp)
target_link_libraries(cx-gpui-tab-view-example PRIVATE CX::GPUIUtilities)
add_executable(cx-gpui-data-table-example EXCLUDE_FROM_ALL examples/gpui-data-table/main.cpp)
target_link_libraries(cx-gpui-data-table-example PRIVATE CX::GPUIUtilities)
add_executable(cx-gpui-text-editor-example EXCLUDE_FROM_ALL examples/gpui-text-editor/main.cpp)
target_link_libraries(cx-gpui-text-editor-example PRIVATE CX::GPUIUtilities)

option(CX_ENABLE_GPUI "Build the optional native GPUI window and drawing backend" OFF)
option(CX_GPUI_DEBUG_MATERIALS "Build the optional CXDBG material viewer in GPUI" OFF)
option(CX_GPUI_GLX "Select the optional Linux GPUI GLX renderer" OFF)
option(CX_GPUI_XFT "Enable UTF-8 Xft text in the Linux X11 renderer" OFF)
if(CX_GPUI_XFT AND (NOT CX_ENABLE_GPUI OR NOT CMAKE_SYSTEM_NAME STREQUAL "Linux" OR CX_GPUI_GLX))
  message(FATAL_ERROR "CX_GPUI_XFT requires the Linux X11 GPUI renderer")
endif()
if(CX_GPUI_GLX AND (NOT CX_ENABLE_GPUI OR NOT CMAKE_SYSTEM_NAME STREQUAL "Linux"))
  message(FATAL_ERROR "CX_GPUI_GLX requires the Linux GPUI window backend")
endif()
if(CX_GPUI_DEBUG_MATERIALS AND NOT CX_ENABLE_GPUI)
  message(FATAL_ERROR "CX_GPUI_DEBUG_MATERIALS requires CX_ENABLE_GPUI")
endif()
if(CX_ENABLE_GPUI)
  add_library(cx-gpui STATIC support/cx/gpui/window_session.cpp)
  add_library(CX::GPUI ALIAS cx-gpui)
  target_link_libraries(cx-gpui PUBLIC CX::GPUIValues CX::GPUIImage CX::GPUIUtilities)
  add_executable(cx-tensor-gpui-example EXCLUDE_FROM_ALL examples/cx-tensor-gpui/main.cpp)
  target_link_libraries(cx-tensor-gpui-example PRIVATE CX::GPUI CX::GPUIAsync CX::GPUIIPC
    CX::GPUILogging CX::TensorModel)
  if(WIN32)
    target_sources(cx-gpui PRIVATE support/cx/gpui/window_win.cpp support/cx/gpui/renderer_d2d.cpp support/cx/gpui/clipboard_win.cpp support/cx/gpui/file_dialog_win.cpp support/cx/gpui/accessibility_win.cpp support/cx/gpui/ime_win.cpp)
    target_compile_definitions(cx-gpui PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(cx-gpui PUBLIC user32 gdi32 d2d1 dwrite ole32 oleaut32 oleacc uuid imm32 comdlg32)
  elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    find_package(X11 REQUIRED)
    target_sources(cx-gpui PRIVATE support/cx/gpui/window_x11.cpp support/cx/gpui/clipboard_x11.cpp support/cx/gpui/file_dialog_x11.cpp)
    target_link_libraries(cx-gpui PUBLIC X11::X11)
    if(CX_GPUI_GLX)
      find_package(OpenGL REQUIRED COMPONENTS OpenGL GLX)
      target_sources(cx-gpui PRIVATE support/cx/gpui/renderer_glx.cpp)
      target_link_libraries(cx-gpui PUBLIC OpenGL::OpenGL OpenGL::GLX)
    else()
      target_sources(cx-gpui PRIVATE support/cx/gpui/renderer_x11.cpp)
      if(CX_GPUI_XFT)
        find_package(PkgConfig REQUIRED)
        pkg_check_modules(CX_XFT REQUIRED IMPORTED_TARGET xft)
        target_compile_definitions(cx-gpui PRIVATE CX_GPUI_USE_XFT=1)
        target_link_libraries(cx-gpui PUBLIC PkgConfig::CX_XFT)
      endif()
    endif()
  else()
    message(FATAL_ERROR "The native GPUI backend is available for Windows and Linux X11")
  endif()
  add_executable(cx-gpui-counter EXCLUDE_FROM_ALL examples/gpui-counter/main.cpp)
  target_link_libraries(cx-gpui-counter PRIVATE CX::GPUI)
  add_executable(cx-gpui-declarative EXCLUDE_FROM_ALL examples/gpui-declarative/counter.cpp)
  target_link_libraries(cx-gpui-declarative PRIVATE CX::GPUI)
  add_executable(cx-gpui-command-palette EXCLUDE_FROM_ALL examples/gpui-declarative/command_palette.cpp)
  target_link_libraries(cx-gpui-command-palette PRIVATE CX::GPUI)
  add_executable(cx-gpui-slider EXCLUDE_FROM_ALL examples/gpui-declarative/slider.cpp)
  target_link_libraries(cx-gpui-slider PRIVATE CX::GPUI)
  add_executable(cx-gpui-text-field EXCLUDE_FROM_ALL examples/gpui-declarative/text_field.cpp)
  target_link_libraries(cx-gpui-text-field PRIVATE CX::GPUI)
  add_executable(cx-gpui-debug-view EXCLUDE_FROM_ALL examples/gpui-debug-view/main.cpp)
  target_link_libraries(cx-gpui-debug-view PRIVATE CX::GPUI)
  add_executable(cx-gpui-file-browser EXCLUDE_FROM_ALL examples/gpui-file-browser/main.cpp)
  target_link_libraries(cx-gpui-file-browser PRIVATE CX::GPUI)
  add_executable(cx-gpui-owned-image-example EXCLUDE_FROM_ALL examples/gpui-owned-image/main.cpp)
  target_link_libraries(cx-gpui-owned-image-example PRIVATE CX::GPUI CX::GPUIImage)
  add_executable(cx-gpui-model-settings-native EXCLUDE_FROM_ALL examples/gpui-model-settings/main.cpp)
  target_link_libraries(cx-gpui-model-settings-native PRIVATE CX::GPUI CX::GPUIModel)
  if(WIN32)
    add_executable(cx-gpui-d2d-lifecycle-example EXCLUDE_FROM_ALL examples/gpui-d2d-lifecycle/main.cpp)
    target_link_libraries(cx-gpui-d2d-lifecycle-example PRIVATE CX::GPUI CX::GPUIImage)
  endif()
  if(TARGET CX::IPCModel)
    add_executable(cx-gpui-ipc-example EXCLUDE_FROM_ALL examples/gpui-ipc/main.cpp)
    target_link_libraries(cx-gpui-ipc-example PRIVATE CX::GPUI CX::IPCModel)
  endif()
  install(TARGETS cx-gpui cx-gpui-image cx-gpui-utilities ARCHIVE DESTINATION lib COMPONENT GPUI)
endif()
add_executable(cx-gpui-split-panes-example EXCLUDE_FROM_ALL examples/gpui-split-panes/main.cpp)
target_link_libraries(cx-gpui-split-panes-example PRIVATE CX::GPUIUtilities)
add_executable(cx-gpui-combo-box-example EXCLUDE_FROM_ALL examples/gpui-combo-box/main.cpp)
target_link_libraries(cx-gpui-combo-box-example PRIVATE CX::GPUIUtilities)
add_executable(cx-gpui-workbench-example EXCLUDE_FROM_ALL examples/gpui-workbench/main.cpp)
target_link_libraries(cx-gpui-workbench-example PRIVATE CX::GPUIUtilities)
add_executable(cx-gpui-controls-example EXCLUDE_FROM_ALL examples/gpui-controls/main.cpp)
target_link_libraries(cx-gpui-controls-example PRIVATE CX::GPUIUtilities)
add_executable(cx-gpui-tree-table-example EXCLUDE_FROM_ALL examples/gpui-tree-table/main.cpp)
target_link_libraries(cx-gpui-tree-table-example PRIVATE CX::GPUIUtilities)
add_executable(cx-gpui-settings-example EXCLUDE_FROM_ALL examples/gpui-settings/main.cpp)
target_link_libraries(cx-gpui-settings-example PRIVATE CX::GPUIUtilities)
add_executable(cx-gpui-choice-calendar-example EXCLUDE_FROM_ALL examples/gpui-choice-calendar/main.cpp)
target_link_libraries(cx-gpui-choice-calendar-example PRIVATE CX::GPUIUtilities)
add_executable(cx-gpui-notifications-example EXCLUDE_FROM_ALL examples/gpui-notifications/main.cpp)
target_link_libraries(cx-gpui-notifications-example PRIVATE CX::GPUIUtilities)
add_executable(cx-gpui-breadcrumb-example EXCLUDE_FROM_ALL examples/gpui-breadcrumb/main.cpp)
target_link_libraries(cx-gpui-breadcrumb-example PRIVATE CX::GPUIUtilities)
add_executable(cx-gpui-menu-bar-example EXCLUDE_FROM_ALL examples/gpui-menu-bar/main.cpp)
target_link_libraries(cx-gpui-menu-bar-example PRIVATE CX::GPUIValues)
add_executable(cx-gpui-text-find-example EXCLUDE_FROM_ALL examples/gpui-text-find/main.cpp)
target_link_libraries(cx-gpui-text-find-example PRIVATE CX::GPUIUtilities)
add_executable(cx-gpui-source-navigation-example EXCLUDE_FROM_ALL examples/gpui-source-navigation/main.cpp)
target_link_libraries(cx-gpui-source-navigation-example PRIVATE CX::GPUIUtilities)

add_executable(cx-gpui-document-workspace-example EXCLUDE_FROM_ALL examples/gpui-document-workspace/main.cpp)
target_link_libraries(cx-gpui-document-workspace-example PRIVATE CX::GPUIUtilities)

if(TARGET CX::GPUIUtilities)
  add_executable(cx-cps-resource-component-example EXCLUDE_FROM_ALL examples/cps-native-resource-component/main.cpp)
  target_link_libraries(cx-cps-resource-component-example PRIVATE CX::GPUIUtilities CX::Core)
endif()
