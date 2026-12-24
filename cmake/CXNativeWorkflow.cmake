# SPDX-License-Identifier: Apache-2.0
target_sources(cx PRIVATE
  src/generator_plan.cpp
  src/generated_files.cpp
  src/cmake_generated_actions.cpp
  src/ninja_generated_actions.cpp
  src/generate_command.cpp
  src/native_components.cpp
  src/native_resource_outputs.cpp
  src/native_resource_stage.cpp)
