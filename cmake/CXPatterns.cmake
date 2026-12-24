# SPDX-License-Identifier: Apache-2.0
target_sources(cx PRIVATE src/config_patterns.cpp src/native_patterns.cpp src/config_pattern_explain.cpp)
target_link_libraries(cx PRIVATE CX::CoreRegex)
