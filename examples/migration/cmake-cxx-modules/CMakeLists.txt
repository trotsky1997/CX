cmake_minimum_required(VERSION 3.28)
project(named_modules VERSION 1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_EXTENSIONS OFF)
add_subdirectory(lib)
add_executable(app main.cpp)
target_sources(app PRIVATE FILE_SET implementation TYPE CXX_MODULES
  BASE_DIRS app FILES app/detail.cppm)
target_link_libraries(app PRIVATE calc)
