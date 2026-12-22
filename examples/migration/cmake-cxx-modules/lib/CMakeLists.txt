add_library(calc STATIC)
target_sources(calc PUBLIC FILE_SET CXX_MODULES FILES math.cppm)
