#include "lexer/lexer.hh"
#include "utils/colours.hh"

#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

int main(int argc, char **argv) {
  if (argc != 2) {
    std::cerr << xiaoyu::colours::kRed << "Usage: xiaoyu <file.xy>\n"
              << xiaoyu::colours::kReset;
    return 1;
  }

  const std::string path = argv[1];
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    std::cerr << xiaoyu::colours::kRed << "error: could not open file '" << path
              << "'\n"
              << xiaoyu::colours::kReset;
    return 1;
  }

  const std::string source{std::istreambuf_iterator<char>(in),
                           std::istreambuf_iterator<char>()};
  xiaoyu::Lexer lexer(source, path);
  xiaoyu::LexResult result = lexer.tokenize();
  if (!result.errors.empty()) {
    xiaoyu::print_lex_errors(result.errors);
    return 1;
  }

  xiaoyu::print_token_table(result.tokens);
  return 0;
}
