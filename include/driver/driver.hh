#pragma once

#include <optional>
#include <string>

namespace xiaoyu {

enum class Stage { Lex, Parse, Ir, Opt, Asm };

// everything the command line can ask for
struct Options {
  Stage stage = Stage::Ir;
  std::string input;
  std::string output;
  std::string target;
  bool llvm_asm = false;
  bool optimize = true;
  bool allocate_registers = true;
  std::string passes;
  bool help = false;
};

std::optional<Options> parse_options(int argc, char **argv);
void print_usage();
int run(const Options &options);

} // namespace xiaoyu
