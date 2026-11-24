// lexer interface. print_token_table is kept here for now, but i might need to
// move it later somewhere else mayb?

#pragma once

#include "lexer/token.hh"
#include "utils/diagnostic.hh"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace xiaoyu {

// tokens plus every error found while lexing
struct LexResult {
  std::vector<Token> tokens;
  std::vector<Diagnostic> errors;
};

// hand written lexer, walks the source with peek/advance/match
class Lexer {
public:
  Lexer(std::string_view source, std::string_view filename);

  LexResult tokenize();

private:
  Token next_token();
  Token lex_token();

  bool is_at_end() const;
  char peek(std::size_t ahead = 0) const;
  char advance();
  bool match(char expected);

  void skip_whitespace_and_comments();
  void skip_line_comment();
  void skip_number_junk();

  Token make_token(TokenKind kind);
  Token lex_identifier();
  Token lex_number();
  Token lex_string();
  Token lex_char();
  bool lex_escape();
  void report_unrecognized(char first);

  bool lex_digits(int radix, bool required, std::string_view radix_name,
                  bool got_digit = false);
  bool lex_exponent();
  bool lex_suffix(bool &is_float);

  void set_error(std::string message);

  std::string_view source_;
  std::string filename_;
  std::size_t start_ = 0;
  std::size_t current_ = 0;
  std::uint32_t line_ = 1;
  std::uint32_t column_ = 1;
  std::uint32_t start_line_ = 1;
  std::uint32_t start_column_ = 1;
  std::vector<Diagnostic> errors_;
};

void print_token_table(const std::vector<Token> &tokens);

} // namespace xiaoyu
