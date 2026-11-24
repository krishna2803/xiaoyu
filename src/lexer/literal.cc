// literal decoding

#include "lexer/literal.hh"

#include <array>
#include <charconv>
#include <limits>
#include <string>
#include <string_view>

namespace xiaoyu {
namespace {

constexpr int digit_value(char c) {
  if (c >= '0' && c <= '9') {
    return c - '0';
  }
  if (c >= 'a' && c <= 'f') {
    return c - 'a' + 10;
  }
  if (c >= 'A' && c <= 'F') {
    return c - 'A' + 10;
  }
  return -1;
}

constexpr std::array<std::string_view, 2> kFloatSuffixes{"f32", "f64"};

constexpr char escaped_char(char c) {
  switch (c) {
  case 'n':
    return '\n';
  case 't':
    return '\t';
  case 'r':
    return '\r';
  case '0':
    return '\0';
  default:
    return c;
  }
}

} // namespace

// value of an int lexeme, separators and suffix stripped
IntLiteralValue decode_int_literal(std::string_view lexeme) {
  IntLiteralValue result;
  std::uint64_t radix = 10;
  if (lexeme.size() > 1 && lexeme[0] == '0') {
    switch (lexeme[1]) {
    case 'x':
      radix = 16;
      break;
    case 'o':
      radix = 8;
      break;
    case 'b':
      radix = 2;
      break;
    default:
      break;
    }
    if (radix != 10) {
      lexeme.remove_prefix(2);
    }
  }

  constexpr std::uint64_t kMax = std::numeric_limits<std::uint64_t>::max();
  std::size_t i = 0;
  for (; i < lexeme.size(); ++i) {
    char c = lexeme[i];
    if (c == '\'') {
      continue;
    }
    int digit = digit_value(c);
    if (digit < 0 || static_cast<std::uint64_t>(digit) >= radix) {
      break;
    }
    if (result.value > (kMax - static_cast<std::uint64_t>(digit)) / radix) {
      result.overflow = true;
    }
    result.value = result.value * radix + static_cast<std::uint64_t>(digit);
  }
  result.suffix = lexeme.substr(i);
  return result;
}

FloatLiteralValue decode_float_literal(std::string_view lexeme) {
  FloatLiteralValue result;
  for (std::string_view suffix : kFloatSuffixes) {
    if (lexeme.ends_with(suffix)) {
      result.suffix = suffix;
      lexeme.remove_suffix(suffix.size());
      break;
    }
  }

  std::string digits;
  digits.reserve(lexeme.size());
  for (char c : lexeme) {
    if (c != '\'') {
      digits += c;
    }
  }
  std::from_chars(digits.data(), digits.data() + digits.size(), result.value);
  return result;
}

std::string decode_string_literal(std::string_view lexeme) {
  std::string_view body = lexeme.substr(1, lexeme.size() - 2);
  std::string result;
  result.reserve(body.size());
  for (std::size_t i = 0; i < body.size(); ++i) {
    char c = body[i];
    if (c == '\\' && i + 1 < body.size()) {
      c = escaped_char(body[++i]);
    }
    result += c;
  }
  return result;
}

std::uint8_t decode_char_literal(std::string_view lexeme) {
  char c = lexeme[1] == '\\' ? escaped_char(lexeme[2]) : lexeme[1];
  return static_cast<std::uint8_t>(c);
}

} // namespace xiaoyu
