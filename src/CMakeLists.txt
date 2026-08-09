add_executable(
  xiaoyu
  main.cc
)

target_link_libraries(
  xiaoyu
  PRIVATE
    xiaoyu_headers
)

target_compile_features(
  xiaoyu
  PRIVATE
    cxx_std_23
)

target_compile_options(
  xiaoyu
  PRIVATE
    -Wall
    -Wextra
    -Wpedantic
)
