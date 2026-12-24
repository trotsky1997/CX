project(shell_is_not_a_native_action LANGUAGES CXX)
add_custom_command(OUTPUT generated.cpp
  COMMAND sh -c "echo forbidden"
  VERBATIM)
add_executable(app "${CMAKE_CURRENT_BINARY_DIR}/generated.cpp")
