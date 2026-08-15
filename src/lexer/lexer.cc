#include "lexer/lexer.hh"

#include <algorithm>
#include <cctype>
#include <format>
#include <iomanip>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

namespace xiaoyu {
namespace {

constexpr bool is_ident_start(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

constexpr bool is_ident_continue(char c) {
  return is_ident_start(c) || (c >= '0' && c <= '9');
}

constexpr bool is_whitespace(char c) {
  return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

constexpr int digit_value(char c, int radix) {
  int value = -1;
  if (c >= '0' && c <= '9') {
    value = c - '0';
  } else if (c >= 'a' && c <= 'f') {
    value = c - 'a' + 10;
  } else if (c >= 'A' && c <= 'F') {
    value = c - 'A' + 10;
  }
  if (value < 0 || value >= radix) {
    return -1;
  }
  return value;
}

constexpr bool is_float_suffix(std::string_view suffix) {
  return suffix == "f32" || suffix == "f64";
}

constexpr std::string_view kLiteralSuffixes[] = {
    "isize", "usize", "i128", "u128", "i16", "u16", "i32",
    "u32",   "i64",   "u64",  "f32",  "f64", "i8",  "u8",
};

constexpr std::size_t digits_for(std::size_t value) {
  std::size_t digits = 1;
  while (value >= 10) {
    value /= 10;
    ++digits;
  }
  return digits;
}

constexpr std::string render_lexeme(const std::string &in,
                                    std::size_t max_len = 40) {
  std::string out;
  out.reserve(std::min(in.size() + 8, max_len + 3));

  auto append_hex = [&](unsigned char c) {
    static const char *hex = "0123456789abcdef";
    out += "\\x";
    out.push_back(hex[(c >> 4) & 0xF]);
    out.push_back(hex[c & 0xF]);
  };

  for (unsigned char c : in) {
    if (out.size() >= max_len) {
      out += "...";
      break;
    }
    switch (c) {
    case '\\':
      out += "\\\\";
      break;
    case '\n':
      out += "\\n";
      break;
    case '\t':
      out += "\\t";
      break;
    case '\r':
      out += "\\r";
      break;
    default:
      if (std::isprint(c) != 0) {
        out += static_cast<char>(c);
      } else {
        append_hex(c);
      }
    }
  }
  return out;
}

} // namespace

std::string LexError::format() const {
  return std::format("{}:{}:{}: error: {}", filename, location.line,
                     location.column, message);
}

Lexer::Lexer(std::string_view source, std::string_view filename)
    : source_(source), filename_(filename) {}

std::vector<Token> Lexer::tokenize() {
  std::vector<Token> tokens;
  while (!has_error()) {
    Token token = next_token();
    if (has_error()) {
      return {};
    }
    if (token.kind == TokenKind::Eof) {
      break;
    }
    tokens.push_back(std::move(token));
  }
  return tokens;
}

bool Lexer::is_at_end() const { return current_ >= source_.size(); }

char Lexer::peek(std::size_t ahead) const {
  if (current_ + ahead >= source_.size()) {
    return '\0';
  }
  return source_[current_ + ahead];
}

char Lexer::advance() {
  char c = source_[current_++];
  if (c == '\n') {
    ++line_;
    column_ = 1;
  } else if (c == '\r') {
    if (current_ < source_.size() && source_[current_] == '\n') {
      ++current_;
    }
    ++line_;
    column_ = 1;
  } else {
    ++column_;
  }
  return c;
}

bool Lexer::match(char expected) {
  if (is_at_end() || peek() != expected) {
    return false;
  }
  advance();
  return true;
}

void Lexer::set_error(std::string message) {
  error_ = LexError{
      .filename = filename_,
      .location = SourceLocation{start_line_, start_column_},
      .message = std::move(message),
  };
}

Token Lexer::make_token(TokenKind kind) {
  Token token;
  token.kind = kind;
  token.lexeme = std::string(source_.substr(start_, current_ - start_));
  token.location = SourceLocation{start_line_, start_column_};
  return token;
}

void Lexer::skip_line_comment() {
  while (!is_at_end() && peek() != '\n' && peek() != '\r') {
    advance();
  }
}

void Lexer::skip_whitespace_and_comments() {
  while (!is_at_end()) {
    char c = peek();
    if (is_whitespace(c)) {
      advance();
    } else if (c == '/' && peek(1) == '/') {
      skip_line_comment();
    } else {
      break;
    }
  }
}

Token Lexer::lex_identifier() {
  while (is_ident_continue(peek())) {
    advance();
  }
  std::string_view text = source_.substr(start_, current_ - start_);
  if (auto keyword = keyword_kind(text)) {
    return make_token(*keyword);
  }
  return make_token(TokenKind::Identifier);
}

bool Lexer::lex_digits(int radix, bool required, std::string_view radix_name,
                       bool got_digit) {
  bool last_was_separator = false;

  while (true) {
    char c = peek();
    if (digit_value(c, radix) >= 0) {
      advance();
      got_digit = true;
      last_was_separator = false;
      continue;
    }
    if (c == '\'') {
      if (!got_digit || last_was_separator) {
        start_line_ = line_;
        start_column_ = column_;
        set_error("invalid digit separator");
        return false;
      }
      advance();
      last_was_separator = true;
      continue;
    }
    break;
  }

  if (last_was_separator) {
    start_line_ = line_;
    start_column_ = column_ > 1 ? column_ - 1 : column_;
    set_error("trailing digit separator");
    return false;
  }

  if (required && !got_digit) {
    start_line_ = line_;
    start_column_ = column_;
    char c = peek();
    if (c >= '0' && c <= '9') {
      set_error(std::format("invalid {} digit '{}'", radix_name, c));
    } else {
      set_error(std::format("expected {} digit", radix_name));
    }
    return false;
  }

  return true;
}

bool Lexer::lex_exponent() {
  advance(); // 'e' or 'E'
  if (peek() == '+' || peek() == '-') {
    advance();
  }
  if (digit_value(peek(), 10) < 0) {
    start_line_ = line_;
    start_column_ = column_;
    set_error("expected exponent digit");
    return false;
  }
  return lex_digits(10, true, "exponent");
}

bool Lexer::lex_suffix(bool &is_float) {
  if (!is_ident_start(peek())) {
    return true;
  }

  std::string_view rest = source_.substr(current_);
  for (std::string_view suffix : kLiteralSuffixes) {
    if (!rest.starts_with(suffix)) {
      continue;
    }
    char after = rest.size() > suffix.size() ? rest[suffix.size()] : '\0';
    if (is_ident_continue(after)) {
      continue;
    }

    if (is_float && !is_float_suffix(suffix)) {
      start_line_ = line_;
      start_column_ = column_;
      set_error(std::format("integer suffix '{}' on float literal", suffix));
      return false;
    }
    if (!is_float && is_float_suffix(suffix)) {
      is_float = true;
    }
    for (std::size_t i = 0; i < suffix.size(); ++i) {
      advance();
    }
    return true;
  }

  std::size_t end = current_;
  while (end < source_.size() && is_ident_continue(source_[end])) {
    ++end;
  }
  start_line_ = line_;
  start_column_ = column_;
  set_error(std::format("invalid literal suffix '{}'",
                        source_.substr(current_, end - current_)));
  return false;
}

Token Lexer::lex_number() {
  bool is_float = false;

  if (source_[start_] == '0') {
    char prefix = peek();
    if (prefix == 'x') {
      advance();
      if (!lex_digits(16, true, "hex")) {
        return {};
      }
      if (!lex_suffix(is_float)) {
        return {};
      }
      return make_token(is_float ? TokenKind::FloatLiteral
                                 : TokenKind::IntLiteral);
    }
    if (prefix == 'o') {
      advance();
      if (!lex_digits(8, true, "octal")) {
        return {};
      }
      if (!lex_suffix(is_float)) {
        return {};
      }
      return make_token(is_float ? TokenKind::FloatLiteral
                                 : TokenKind::IntLiteral);
    }
    if (prefix == 'b') {
      advance();
      if (!lex_digits(2, true, "binary")) {
        return {};
      }
      if (!lex_suffix(is_float)) {
        return {};
      }
      return make_token(is_float ? TokenKind::FloatLiteral
                                 : TokenKind::IntLiteral);
    }
  }

  // The first decimal digit was already consumed by next_token().
  if (!lex_digits(10, false, "decimal", true)) {
    return {};
  }

  if (peek() == '.') {
    char next = peek(1);
    bool consume_dot = false;
    if (digit_value(next, 10) >= 0) {
      consume_dot = true;
    } else if (next == 'e' || next == 'E') {
      consume_dot = true;
    } else if (!is_ident_start(next)) {
      consume_dot = true;
    } else {
      std::string_view after_dot = source_.substr(current_ + 1);
      if (after_dot.starts_with("f32") || after_dot.starts_with("f64")) {
        char after = after_dot.size() > 3 ? after_dot[3] : '\0';
        if (!is_ident_continue(after)) {
          consume_dot = true;
        }
      }
    }

    if (consume_dot) {
      advance();
      is_float = true;
      if (digit_value(peek(), 10) >= 0 || peek() == '\'') {
        if (!lex_digits(10, peek() == '\'', "decimal")) {
          return {};
        }
      }
    }
  }

  if (peek() == 'e' || peek() == 'E') {
    is_float = true;
    if (!lex_exponent()) {
      return {};
    }
  }

  if (!lex_suffix(is_float)) {
    return {};
  }

  return make_token(is_float ? TokenKind::FloatLiteral : TokenKind::IntLiteral);
}

Token Lexer::lex_string() {
  while (!is_at_end()) {
    char c = peek();
    if (c == '"') {
      advance();
      return make_token(TokenKind::StringLiteral);
    }
    if (c == '\n' || c == '\r') {
      set_error("string literal cannot span multiple lines");
      return {};
    }
    if (c == '\\') {
      advance();
      if (is_at_end()) {
        set_error("unterminated string literal");
        return {};
      }
      char esc = peek();
      switch (esc) {
      case 'n':
      case 't':
      case 'r':
      case '\\':
      case '"':
      case '0':
        advance();
        break;
      default:
        start_line_ = line_;
        start_column_ = column_ > 1 ? column_ - 1 : column_;
        if (esc == '\n' || esc == '\r' || esc == '\0') {
          set_error("unterminated escape sequence");
        } else {
          set_error(std::format("unknown escape sequence '\\{}'", esc));
        }
        return {};
      }
      continue;
    }
    advance();
  }
  set_error("unterminated string literal");
  return {};
}

Token Lexer::next_token() {
  skip_whitespace_and_comments();
  if (has_error()) {
    return {};
  }

  start_ = current_;
  start_line_ = line_;
  start_column_ = column_;

  if (is_at_end()) {
    return make_token(TokenKind::Eof);
  }

  char c = advance();
  switch (c) {
  case '(':
    return make_token(TokenKind::OpLParen);
  case ')':
    return make_token(TokenKind::OpRParen);
  case '{':
    return make_token(TokenKind::OpLCurl);
  case '}':
    return make_token(TokenKind::OpRCurl);
  case '[':
    return make_token(TokenKind::OpLSquare);
  case ']':
    return make_token(TokenKind::OpRSquare);
  case ',':
    return make_token(TokenKind::OpComma);
  case ';':
    return make_token(TokenKind::OpSemicolon);
  case ':':
    return make_token(TokenKind::OpColon);
  case '.':
    return make_token(TokenKind::OpPeriod);
  case '?':
    return make_token(TokenKind::OpQuestion);
  case '+':
    return make_token(TokenKind::OpAdd);
  case '*':
    return make_token(TokenKind::OpMul);
  case '/':
    return make_token(TokenKind::OpDiv);
  case '%':
    return make_token(TokenKind::OpMod);
  case '^':
    return make_token(TokenKind::OpCaret);
  case '~':
    return make_token(TokenKind::OpTilde);
  case '`':
    return make_token(TokenKind::OpBacktick);
  case '-':
    if (match('>')) {
      return make_token(TokenKind::OpArrow);
    }
    return make_token(TokenKind::OpSub);
  case '&':
    if (match('&')) {
      return make_token(TokenKind::OpAnd);
    }
    return make_token(TokenKind::OpAmp);
  case '|':
    if (match('|')) {
      return make_token(TokenKind::OpOr);
    }
    return make_token(TokenKind::OpPipe);
  case '=':
    if (match('=')) {
      return make_token(TokenKind::OpEq);
    }
    return make_token(TokenKind::OpAssign);
  case '!':
    if (match('=')) {
      return make_token(TokenKind::OpNeq);
    }
    return make_token(TokenKind::OpNot);
  case '<':
    if (match('<')) {
      return make_token(TokenKind::OpLShift);
    }
    if (match('=')) {
      return make_token(TokenKind::OpLeq);
    }
    return make_token(TokenKind::OpLt);
  case '>':
    if (match('>')) {
      return make_token(TokenKind::OpRShift);
    }
    if (match('=')) {
      return make_token(TokenKind::OpGeq);
    }
    return make_token(TokenKind::OpGt);
  case '"':
    return lex_string();
  default:
    if (is_ident_start(c)) {
      return lex_identifier();
    }
    if (c >= '0' && c <= '9') {
      return lex_number();
    }
    if (std::isprint(static_cast<unsigned char>(c)) != 0) {
      set_error(std::format("unrecognized character '{}'", c));
    } else {
      set_error(std::format("unrecognized character U+{:02X}",
                            static_cast<unsigned char>(c)));
    }
    return {};
  }
}

void print_token_table(const std::vector<Token> &tokens) {
  std::size_t idx_w = std::max<std::size_t>(3, digits_for(tokens.size()));
  std::size_t lex_w = std::string("Lexeme").size();
  std::size_t type_w = std::string("Token").size();
  std::size_t line_w = std::string("Line").size();
  std::size_t col_w = std::string("Col").size();

  std::vector<std::string> rendered;
  rendered.reserve(tokens.size());

  std::uint32_t max_line = 0;
  std::uint32_t max_col = 0;
  for (const Token &token : tokens) {
    std::string lexeme = render_lexeme(token.lexeme);
    lex_w = std::max(lex_w, lexeme.size());
    type_w = std::max(type_w, to_string(token.kind).size());
    max_line = std::max(max_line, token.location.line);
    max_col = std::max(max_col, token.location.column);
    rendered.push_back(std::move(lexeme));
  }
  line_w = std::max(line_w, std::to_string(max_line).size());
  col_w = std::max(col_w, std::to_string(max_col).size());

  auto print_sep = [&]() {
    auto dash = [&](std::size_t n) {
      for (std::size_t i = 0; i < n; ++i) {
        std::cout << '-';
      }
    };
    std::cout << '+';
    dash(idx_w + 2);
    std::cout << '+';
    dash(lex_w + 2);
    std::cout << '+';
    dash(type_w + 2);
    std::cout << '+';
    dash(line_w + 2);
    std::cout << '+';
    dash(col_w + 2);
    std::cout << "+\n";
  };

  auto setw_i = [](std::size_t w) { return std::setw(static_cast<int>(w)); };

  print_sep();
  std::cout << "| " << setw_i(idx_w) << std::right << "Idx" << " | "
            << setw_i(lex_w) << std::left << "Lexeme" << " | " << setw_i(type_w)
            << std::left << "Token"
            << " | " << setw_i(line_w) << std::right << "Line" << " | "
            << setw_i(col_w) << std::right << "Col" << " |\n";
  print_sep();

  for (std::size_t i = 0; i < tokens.size(); ++i) {
    const Token &token = tokens[i];
    std::cout << "| " << setw_i(idx_w) << std::right << (i + 1) << " | "
              << setw_i(lex_w) << std::left << rendered[i] << " | "
              << setw_i(type_w) << std::left << to_string(token.kind) << " | "
              << setw_i(line_w) << std::right << token.location.line << " | "
              << setw_i(col_w) << std::right << token.location.column << " |\n";
  }
  print_sep();
  std::cout << tokens.size() << " token" << (tokens.size() == 1 ? "" : "s")
            << "\n";
}

} // namespace xiaoyu
