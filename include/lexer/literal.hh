// turns literal lexemes into actual values for semantic analysis and code
// generation

#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace xiaoyu {

// value of an int literal, plus its suffix and whether it overflowed
struct IntLiteralValue {
  std::uint64_t value = 0;
  std::string_view suffix;
  bool overflow = false;
};

// value of a float literal and its suffix
struct FloatLiteralValue {
  double value = 0.0;
  std::string_view suffix;
};

IntLiteralValue decode_int_literal(std::string_view lexeme);
FloatLiteralValue decode_float_literal(std::string_view lexeme);
std::string decode_string_literal(std::string_view lexeme);
std::uint8_t decode_char_literal(std::string_view lexeme);

} // namespace xiaoyu
