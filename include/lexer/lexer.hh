#pragma once

#include "lexer/token.hh"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace xiaoyu {

struct LexError {
  std::string filename;
  SourceLocation location;
  std::string message;

  std::string format() const;
};

class Lexer {
public:
  Lexer(std::string_view source, std::string_view filename);

  std::vector<Token> tokenize();

  bool has_error() const { return error_.has_value(); }
  const LexError &error() const { return *error_; }

private:
  Token next_token();

  bool is_at_end() const;
  char peek(std::size_t ahead = 0) const;
  char advance();
  bool match(char expected);

  void skip_whitespace_and_comments();
  void skip_line_comment();

  Token make_token(TokenKind kind);
  Token lex_identifier();
  Token lex_number();
  Token lex_string();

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
  std::optional<LexError> error_;
};

void print_token_table(const std::vector<Token> &tokens);

} // namespace xiaoyu
