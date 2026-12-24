cmake_minimum_required(VERSION 3.20)
project(generated_chain LANGUAGES CXX)
configure_file(data.txt "${CMAKE_CURRENT_BINARY_DIR}/seed-base.txt" COPYONLY)
add_custom_command(
  OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/seed.txt"
  COMMAND python3 "${CMAKE_CURRENT_SOURCE_DIR}/generator.py" --mode seed
          --input "${CMAKE_CURRENT_BINARY_DIR}/seed-base.txt"
          --output "${CMAKE_CURRENT_BINARY_DIR}/seed.txt"
  DEPENDS generator.py "${CMAKE_CURRENT_BINARY_DIR}/seed-base.txt"
  VERBATIM)
add_custom_command(
  OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/generated.cpp"
         "${CMAKE_CURRENT_BINARY_DIR}/generated.hpp"
  COMMAND python3 "${CMAKE_CURRENT_SOURCE_DIR}/generator.py" --mode source
          --input "${CMAKE_CURRENT_BINARY_DIR}/seed.txt"
          --source "${CMAKE_CURRENT_BINARY_DIR}/generated.cpp"
          --header "${CMAKE_CURRENT_BINARY_DIR}/generated.hpp"
  DEPENDS generator.py "${CMAKE_CURRENT_BINARY_DIR}/seed.txt"
  VERBATIM)
add_custom_target(headers ALL DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/generated.hpp")
add_custom_target(announce ALL
  COMMAND python3 "${CMAKE_CURRENT_SOURCE_DIR}/generator.py" --mode announce
  DEPENDS generator.py
  VERBATIM)
add_executable(app main.cpp "${CMAKE_CURRENT_BINARY_DIR}/generated.cpp")
target_include_directories(app PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
add_dependencies(app headers)
