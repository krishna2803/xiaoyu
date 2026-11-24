#include "lexer/lexer.hh"
#include "utils/colours.hh"

#include <algorithm>
#include <array>
#include <cstdint>
#include <format>
#include <iostream>
#include <string>
#include <string_view>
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

constexpr bool is_ascii_print(char c) {
  auto u = static_cast<unsigned char>(c);
  return u >= 0x20 && u <= 0x7E;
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

// a type suffix on a number literal
struct Suffix {
  std::string_view text;
  bool floating;
};

constexpr std::array kSuffixes{
    Suffix{"isize", false}, Suffix{"usize", false}, Suffix{"i128", false},
    Suffix{"u128", false},  Suffix{"i16", false},   Suffix{"u16", false},
    Suffix{"i32", false},   Suffix{"u32", false},   Suffix{"i64", false},
    Suffix{"u64", false},   Suffix{"f32", true},    Suffix{"f64", true},
    Suffix{"i8", false},    Suffix{"u8", false},
};

constexpr bool is_escape(char c) {
  switch (c) {
  case 'n':
  case 't':
  case 'r':
  case '\\':
  case '"':
  case '\'':
  case '0':
    return true;
  default:
    return false;
  }
}

constexpr bool is_utf8_continuation(char c) {
  return (static_cast<unsigned char>(c) & 0xC0) == 0x80;
}

constexpr std::size_t utf8_sequence_length(unsigned char lead) {
  if (lead >= 0xC2 && lead <= 0xDF) {
    return 2;
  }
  if (lead >= 0xE0 && lead <= 0xEF) {
    return 3;
  }
  if (lead >= 0xF0 && lead <= 0xF4) {
    return 4;
  }
  return 1;
}

} // namespace

Lexer::Lexer(std::string_view source, std::string_view filename)
    : source_(source), filename_(filename) {}

LexResult Lexer::tokenize() {
  LexResult result;
  for (;;) {
    std::size_t error_count = errors_.size();
    Token token = next_token();
    if (errors_.size() > error_count) {
      continue;
    }
    if (token.kind == TokenKind::Eof) {
      break;
    }
    result.tokens.push_back(std::move(token));
  }
  result.errors = std::move(errors_);
  return result;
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
  errors_.push_back(Diagnostic{
      .filename = filename_,
      .location = SourceLocation{start_line_, start_column_},
      .message = std::move(message),
  });
}

Token Lexer::make_token(TokenKind kind) {
  return Token{
      .kind = kind,
      .lexeme = std::string(source_.substr(start_, current_ - start_)),
      .location = SourceLocation{start_line_, start_column_},
  };
}

void Lexer::skip_line_comment() {
  while (!is_at_end() && peek() != '\n' && peek() != '\r') {
    advance();
  }
}

void Lexer::skip_number_junk() {
  while (!is_at_end() && (is_ident_continue(peek()) || peek() == '\'')) {
    advance();
  }
}

void Lexer::skip_whitespace_and_comments() {
  while (!is_at_end()) {
    if (is_whitespace(peek())) {
      advance();
    } else if (peek() == '/' && peek(1) == '/') {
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

// digits in a radix with ' separators, reports missing or bad digits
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
  advance();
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

// an i32 / u8 / f64 style suffix right after a number
bool Lexer::lex_suffix(bool &is_float) {
  if (!is_ident_start(peek())) {
    return true;
  }

  std::string_view rest = source_.substr(current_);
  for (Suffix suffix : kSuffixes) {
    if (!rest.starts_with(suffix.text)) {
      continue;
    }
    char after =
        rest.size() > suffix.text.size() ? rest[suffix.text.size()] : '\0';
    if (is_ident_continue(after)) {
      continue;
    }

    if (is_float && !suffix.floating) {
      start_line_ = line_;
      start_column_ = column_;
      set_error(
          std::format("integer suffix '{}' on float literal", suffix.text));
      return false;
    }
    if (!is_float && suffix.floating) {
      is_float = true;
    }
    for (std::size_t i = 0; i < suffix.text.size(); ++i) {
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

// ints with 0x/0o/0b prefixes, floats with . and exponents, then the suffix
Token Lexer::lex_number() {
  bool is_float = false;

  if (source_[start_] == '0') {
    char prefix = peek();
    if (prefix == 'x' || prefix == 'o' || prefix == 'b') {
      int radix = prefix == 'x' ? 16 : prefix == 'o' ? 8 : 2;
      const char *name = prefix == 'x'   ? "hex"
                         : prefix == 'o' ? "octal"
                                         : "binary";
      advance();
      if (!lex_digits(radix, true, name)) {
        skip_number_junk();
        return {};
      }
      if (!lex_suffix(is_float)) {
        skip_number_junk();
        return {};
      }
      return make_token(is_float ? TokenKind::FloatLiteral
                                 : TokenKind::IntLiteral);
    }
  }

  if (!lex_digits(10, false, "decimal", true)) {
    skip_number_junk();
    return {};
  }

  if (peek() == '.') {
    char next = peek(1);
    bool consume_dot = false;
    if (digit_value(next, 10) >= 0 || next == 'e' || next == 'E') {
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
          skip_number_junk();
          return {};
        }
      }
    }
  }

  if (peek() == 'e' || peek() == 'E') {
    is_float = true;
    if (!lex_exponent()) {
      skip_number_junk();
      return {};
    }
  }

  if (!lex_suffix(is_float)) {
    skip_number_junk();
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
      if (!lex_escape()) {
        return {};
      }
      continue;
    }
    advance();
  }
  set_error("unterminated string literal");
  return {};
}

// a character literal: one ascii char or one escape
Token Lexer::lex_char() {
  std::size_t length = 0;
  bool valid = true;
  while (!is_at_end() && peek() != '\'') {
    char c = peek();
    if (c == '\n' || c == '\r') {
      set_error("unterminated character literal");
      return {};
    }
    advance();
    ++length;
    if (c == '\\') {
      if (is_at_end()) {
        break;
      }
      std::size_t errors = errors_.size();
      if (!lex_escape()) {
        return {};
      }
      valid = valid && errors_.size() == errors;
    } else if (static_cast<unsigned char>(c) >= 0x80 && valid) {
      set_error("character literal must be ASCII; use a string instead");
      valid = false;
    }
  }
  if (is_at_end()) {
    set_error("unterminated character literal");
    return {};
  }
  advance();
  if (!valid) {
    return {};
  }
  if (length != 1) {
    set_error(length == 0
                  ? "empty character literal"
                  : "character literal must contain exactly one character");
    return {};
  }
  return make_token(TokenKind::CharLiteral);
}

// Called with the backslash consumed. Unknown escapes are reported and
// skipped so lexing can continue; only a line break ends the literal.
bool Lexer::lex_escape() {
  char esc = peek();
  if (is_escape(esc)) {
    advance();
    return true;
  }
  start_line_ = line_;
  start_column_ = column_ > 1 ? column_ - 1 : column_;
  if (esc == '\n' || esc == '\r') {
    set_error("unterminated escape sequence");
    return false;
  }
  set_error(std::format("unknown escape sequence '\\{}'", esc));
  advance();
  return true;
}

Token Lexer::next_token() {
  std::size_t before_skip = current_;
  skip_whitespace_and_comments();
  bool space_before = current_ != before_skip;

  start_ = current_;
  start_line_ = line_;
  start_column_ = column_;

  if (is_at_end()) {
    return make_token(TokenKind::Eof);
  }

  Token token = lex_token();
  token.space_before = space_before;
  return token;
}

// one token, maximal munch for the operators
Token Lexer::lex_token() {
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
    return make_token(match('>') ? TokenKind::OpArrow : TokenKind::OpSub);
  case '&':
    return make_token(match('&') ? TokenKind::OpAnd : TokenKind::OpAmp);
  case '|':
    return make_token(match('|') ? TokenKind::OpOr : TokenKind::OpPipe);
  case '=':
    return make_token(match('=') ? TokenKind::OpEq : TokenKind::OpAssign);
  case '!':
    return make_token(match('=') ? TokenKind::OpNeq : TokenKind::OpNot);
  case '<':
    if (match('<')) {
      return make_token(TokenKind::OpLShift);
    }
    return make_token(match('=') ? TokenKind::OpLeq : TokenKind::OpLt);
  case '>':
    if (match('>')) {
      return make_token(TokenKind::OpRShift);
    }
    return make_token(match('=') ? TokenKind::OpGeq : TokenKind::OpGt);
  case '"':
    return lex_string();
  case '\'':
    return lex_char();
  default:
    if (is_ident_start(c)) {
      return lex_identifier();
    }
    if (c >= '0' && c <= '9') {
      return lex_number();
    }
    report_unrecognized(c);
    return {};
  }
}

void Lexer::report_unrecognized(char first) {
  if (is_ascii_print(first)) {
    set_error(std::format("unrecognized character '{}'", first));
    return;
  }

  auto lead = static_cast<unsigned char>(first);
  std::size_t length = utf8_sequence_length(lead);
  std::size_t available = 1;
  while (available < length && is_utf8_continuation(peek(available - 1))) {
    ++available;
  }
  if (length == 1 || available < length) {
    set_error(std::format("invalid byte 0x{:02X}", lead));
    return;
  }

  std::uint32_t code_point = lead & (0x7F >> length);
  for (std::size_t i = 1; i < length; ++i) {
    code_point =
        (code_point << 6) | (static_cast<unsigned char>(advance()) & 0x3F);
  }
  set_error(std::format("unrecognized character U+{:04X}", code_point));
}

void print_token_table(const std::vector<Token> &tokens) {
  std::size_t lex_w = std::string_view{"Token"}.size();
  std::size_t tok_w = std::string_view{"Token_Type"}.size();
  for (const auto &token : tokens) {
    lex_w = std::max(lex_w, token.lexeme.size());
    tok_w = std::max(tok_w, to_string(token.kind).size());
  }

  std::cout << std::format("{}{:<{}}{}  {}{:<{}}{}  {}{}{}\n", colours::kCyan,
                           "Token", lex_w, colours::kReset, colours::kCyan,
                           "Token_Type", tok_w, colours::kReset, colours::kCyan,
                           "Loc", colours::kReset);
  for (const auto &token : tokens) {
    std::cout << std::format(
        "{}{:<{}}{}  {}{:<{}}{}  {}{}:{}{}\n", colours::kGreen, token.lexeme,
        lex_w, colours::kReset, colours::kYellow, to_string(token.kind), tok_w,
        colours::kReset, colours::kBlue, token.location.line,
        token.location.column, colours::kReset);
  }
}
} // namespace xiaoyu
