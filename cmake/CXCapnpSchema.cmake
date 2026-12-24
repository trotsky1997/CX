# SPDX-License-Identifier: Apache-2.0
include("${CMAKE_CURRENT_LIST_DIR}/CXModelCapnpSchemaLibrary.cmake")
if(TARGET cx)
  target_sources(cx PRIVATE src/capnp_command.cpp src/native_capnp_generation.cpp src/native_capnp_workflow.cpp)
  target_link_libraries(cx PRIVATE CX::ModelCapnpSchema)
  if(TARGET CX::ModelBuildArtifacts)
    target_link_libraries(cx PRIVATE CX::ModelBuildArtifacts)
  endif()
endif()
