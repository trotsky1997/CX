add_library(answer STATIC answer.cpp header_impl.cpp)
target_sources(answer PUBLIC FILE_SET HEADERS FILES api.hpp header_impl.cpp)
target_sources(answer PRIVATE FILE_SET detail TYPE HEADERS
  BASE_DIRS private FILES private/detail.hpp)
target_sources(answer INTERFACE FILE_SET consumer TYPE HEADERS
  BASE_DIRS ../consumer FILES ../consumer/use.hpp)
