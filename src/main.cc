#include "driver/driver.hh"

int main(int argc, char **argv) {
  std::optional<xiaoyu::Options> options = xiaoyu::parse_options(argc, argv);
  if (!options) {
    return 1;
  }
  return xiaoyu::run(*options);
}
