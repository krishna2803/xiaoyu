add_library(xiaoyu_headers INTERFACE)

target_include_directories(
  xiaoyu_headers
  INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}
)

if(XIAOYU_COLOURS)
  target_compile_definitions(
    xiaoyu_headers
    INTERFACE
      XIAOYU_COLOURS
  )
endif()

add_library(xiaoyu::headers ALIAS xiaoyu_headers)
