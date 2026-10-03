#include "lexer/lexer.hh"
#include "parser/parser.hh"
#include "utils/colours.hh"
#include "utils/diagnostic.hh"

#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <string_view>

int main(int argc, char **argv) {
  bool lex_only = false;
  std::string path;
  if (argc == 3 && std::string_view(argv[1]) == "--lex") {
    lex_only = true;
    path = argv[2];
  } else if (argc == 2) {
    path = argv[1];
  } else {
    std::cerr << xiaoyu::colours::kRed << "Usage: xiaoyu [--lex] <file.xy>\n"
              << xiaoyu::colours::kReset;
    return 1;
  }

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
  xiaoyu::LexResult lex = lexer.tokenize();
  if (!lex.errors.empty()) {
    xiaoyu::print_diagnostics(lex.errors);
    return 1;
  }

  if (lex_only) {
    xiaoyu::print_token_table(lex.tokens);
    return 0;
  }

  xiaoyu::Parser parser(lex.tokens, path);
  xiaoyu::ParseResult parsed = parser.parse();
  if (!parsed.errors.empty()) {
    xiaoyu::print_parse_errors(parsed.errors);
    return 1;
  }

  xiaoyu::print_token_table(lex.tokens);
  return 0;
}
