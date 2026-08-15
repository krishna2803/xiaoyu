#include "lexer/lexer.hh"

#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

int main(int argc, char **argv) {
  if (argc != 2) {
    std::cerr << "Usage: xiaoyu <file.xy>\n";
    return 1;
  }

  const std::string path = argv[1];
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    std::cerr << "error: could not open file '" << path << "'\n";
    return 1;
  }

  const std::string source{std::istreambuf_iterator<char>(in),
                           std::istreambuf_iterator<char>()};
  xiaoyu::Lexer lexer(source, path);
  std::vector<xiaoyu::Token> tokens = lexer.tokenize();
  if (lexer.has_error()) {
    std::cerr << lexer.error().format() << "\n";
    return 1;
  }

  xiaoyu::print_token_table(tokens);
  return 0;
}
