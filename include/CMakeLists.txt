add_library(xiaoyu_headers INTERFACE)

target_include_directories(
  xiaoyu_headers
  INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}
)

add_library(fluids::headers ALIAS xiaoyu_headers)
