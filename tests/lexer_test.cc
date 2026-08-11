#include "lexer/lexer.hh"

#include <gtest/gtest.h>

#include <string>
#include <string_view>
#include <vector>

using xiaoyu::Lexer;
using xiaoyu::Token;
using xiaoyu::TokenKind;

namespace {

struct Expect {
  TokenKind kind;
  std::string_view lexeme;
};

void check_tokens(std::string_view source,
                  const std::vector<Expect> &expected) {
  Lexer lexer(source, "test.xy");
  std::vector<Token> tokens = lexer.tokenize();
  ASSERT_FALSE(lexer.has_error()) << lexer.error().format();
  ASSERT_EQ(tokens.size(), expected.size());
  for (std::size_t i = 0; i < expected.size(); ++i) {
    EXPECT_EQ(tokens[i].kind, expected[i].kind) << "index " << i;
    EXPECT_EQ(tokens[i].lexeme, expected[i].lexeme) << "index " << i;
  }
}

void check_error(std::string_view source, std::string_view contains,
                 std::uint32_t line = 0, std::uint32_t column = 0) {
  Lexer lexer(source, "test.xy");
  lexer.tokenize();
  ASSERT_TRUE(lexer.has_error()) << "expected a lex error";
  EXPECT_NE(lexer.error().format().find(std::string(contains)),
            std::string::npos)
      << lexer.error().format();
  if (line != 0) {
    EXPECT_EQ(lexer.error().location.line, line);
  }
  if (column != 0) {
    EXPECT_EQ(lexer.error().location.column, column);
  }
}

} // namespace

TEST(Lexer, EmptyInput) {
  check_tokens("", {});
  check_tokens("   \n\t  ", {});
}

TEST(Lexer, HelloWorld) {
  check_tokens(R"(
import io.cwrite;

fun main {
  cwrite "hello world!";
}
)",
               {
                   {TokenKind::KwImport, "import"},
                   {TokenKind::Identifier, "io"},
                   {TokenKind::OpPeriod, "."},
                   {TokenKind::Identifier, "cwrite"},
                   {TokenKind::OpSemicolon, ";"},
                   {TokenKind::KwFun, "fun"},
                   {TokenKind::Identifier, "main"},
                   {TokenKind::OpLCurl, "{"},
                   {TokenKind::Identifier, "cwrite"},
                   {TokenKind::StringLiteral, "\"hello world!\""},
                   {TokenKind::OpSemicolon, ";"},
                   {TokenKind::OpRCurl, "}"},
               });
}

TEST(Lexer, AllKeywords) {
  check_tokens(
      "i8 i16 i32 i64 u8 u16 u32 u64 f32 f64 bool isize usize byte "
      "let mut ref opt fun return if else nil match break continue "
      "loop until enum import true false struct",
      {
          {TokenKind::KwI8, "i8"},         {TokenKind::KwI16, "i16"},
          {TokenKind::KwI32, "i32"},       {TokenKind::KwI64, "i64"},
          {TokenKind::KwU8, "u8"},         {TokenKind::KwU16, "u16"},
          {TokenKind::KwU32, "u32"},       {TokenKind::KwU64, "u64"},
          {TokenKind::KwF32, "f32"},       {TokenKind::KwF64, "f64"},
          {TokenKind::KwBool, "bool"},     {TokenKind::KwIsize, "isize"},
          {TokenKind::KwUsize, "usize"},   {TokenKind::KwByte, "byte"},
          {TokenKind::KwLet, "let"},       {TokenKind::KwMut, "mut"},
          {TokenKind::KwRef, "ref"},       {TokenKind::KwOpt, "opt"},
          {TokenKind::KwFun, "fun"},       {TokenKind::KwReturn, "return"},
          {TokenKind::KwIf, "if"},         {TokenKind::KwElse, "else"},
          {TokenKind::KwNil, "nil"},       {TokenKind::KwMatch, "match"},
          {TokenKind::KwBreak, "break"},   {TokenKind::KwContinue, "continue"},
          {TokenKind::KwLoop, "loop"},     {TokenKind::KwUntil, "until"},
          {TokenKind::KwEnum, "enum"},     {TokenKind::KwImport, "import"},
          {TokenKind::KwTrue, "true"},     {TokenKind::KwFalse, "false"},
          {TokenKind::KwStruct, "struct"},
      });
}

TEST(Lexer, AllOperators) {
  check_tokens("-> . ? = + - * / % && || ! == != > < >= <= & | ^ ~ << >> , ; : "
               "( ) { } [ ] `",
               {
                   {TokenKind::OpArrow, "->"},   {TokenKind::OpPeriod, "."},
                   {TokenKind::OpQuestion, "?"}, {TokenKind::OpAssign, "="},
                   {TokenKind::OpAdd, "+"},      {TokenKind::OpSub, "-"},
                   {TokenKind::OpMul, "*"},      {TokenKind::OpDiv, "/"},
                   {TokenKind::OpMod, "%"},      {TokenKind::OpAnd, "&&"},
                   {TokenKind::OpOr, "||"},      {TokenKind::OpNot, "!"},
                   {TokenKind::OpEq, "=="},      {TokenKind::OpNeq, "!="},
                   {TokenKind::OpGt, ">"},       {TokenKind::OpLt, "<"},
                   {TokenKind::OpGeq, ">="},     {TokenKind::OpLeq, "<="},
                   {TokenKind::OpAmp, "&"},      {TokenKind::OpPipe, "|"},
                   {TokenKind::OpCaret, "^"},    {TokenKind::OpTilde, "~"},
                   {TokenKind::OpLShift, "<<"},  {TokenKind::OpRShift, ">>"},
                   {TokenKind::OpComma, ","},    {TokenKind::OpSemicolon, ";"},
                   {TokenKind::OpColon, ":"},    {TokenKind::OpLParen, "("},
                   {TokenKind::OpRParen, ")"},   {TokenKind::OpLCurl, "{"},
                   {TokenKind::OpRCurl, "}"},    {TokenKind::OpLSquare, "["},
                   {TokenKind::OpRSquare, "]"},  {TokenKind::OpBacktick, "`"},
               });
}

TEST(Lexer, Identifiers) {
  check_tokens("foo _bar Baz123 io", {
                                         {TokenKind::Identifier, "foo"},
                                         {TokenKind::Identifier, "_bar"},
                                         {TokenKind::Identifier, "Baz123"},
                                         {TokenKind::Identifier, "io"},
                                     });
}

TEST(Lexer, IntegerLiterals) {
  check_tokens("69 1'000'000 0x2A 0o52 0b101 0 08 42i32 7u8 1isize",
               {
                   {TokenKind::IntLiteral, "69"},
                   {TokenKind::IntLiteral, "1'000'000"},
                   {TokenKind::IntLiteral, "0x2A"},
                   {TokenKind::IntLiteral, "0o52"},
                   {TokenKind::IntLiteral, "0b101"},
                   {TokenKind::IntLiteral, "0"},
                   {TokenKind::IntLiteral, "08"},
                   {TokenKind::IntLiteral, "42i32"},
                   {TokenKind::IntLiteral, "7u8"},
                   {TokenKind::IntLiteral, "1isize"},
               });
}

TEST(Lexer, FloatLiterals) {
  check_tokens("1.0 1. 1e4 1.5e-4 1e+4 1e-4 1f32 2.5f64 0.5",
               {
                   {TokenKind::FloatLiteral, "1.0"},
                   {TokenKind::FloatLiteral, "1."},
                   {TokenKind::FloatLiteral, "1e4"},
                   {TokenKind::FloatLiteral, "1.5e-4"},
                   {TokenKind::FloatLiteral, "1e+4"},
                   {TokenKind::FloatLiteral, "1e-4"},
                   {TokenKind::FloatLiteral, "1f32"},
                   {TokenKind::FloatLiteral, "2.5f64"},
                   {TokenKind::FloatLiteral, "0.5"},
               });
}

TEST(Lexer, TrailingDotVsFieldAccess) {
  check_tokens("1.foo 1.f32 1.;", {
                                      {TokenKind::IntLiteral, "1"},
                                      {TokenKind::OpPeriod, "."},
                                      {TokenKind::Identifier, "foo"},
                                      {TokenKind::FloatLiteral, "1.f32"},
                                      {TokenKind::FloatLiteral, "1."},
                                      {TokenKind::OpSemicolon, ";"},
                                  });
}

TEST(Lexer, CommentsAreSkipped) {
  check_tokens("let x // rest\n= 1", {
                                         {TokenKind::KwLet, "let"},
                                         {TokenKind::Identifier, "x"},
                                         {TokenKind::OpAssign, "="},
                                         {TokenKind::IntLiteral, "1"},
                                     });
}

TEST(Lexer, SlashStarIsTwoOperators) {
  check_tokens("/*", {
                         {TokenKind::OpDiv, "/"},
                         {TokenKind::OpMul, "*"},
                     });
}

TEST(Lexer, StringEscapes) {
  check_tokens(R"("hello\n\t\\\"\0")",
               {
                   {TokenKind::StringLiteral, "\"hello\\n\\t\\\\\\\"\\0\""},
               });
}

TEST(Lexer, Locations) {
  Lexer lexer("let x\n= 1", "test.xy");
  std::vector<Token> tokens = lexer.tokenize();
  ASSERT_FALSE(lexer.has_error());
  ASSERT_EQ(tokens.size(), 4u);
  EXPECT_EQ(tokens[0].location.line, 1u);
  EXPECT_EQ(tokens[0].location.column, 1u);
  EXPECT_EQ(tokens[1].location.line, 1u);
  EXPECT_EQ(tokens[1].location.column, 5u);
  EXPECT_EQ(tokens[2].location.line, 2u);
  EXPECT_EQ(tokens[2].location.column, 1u);
  EXPECT_EQ(tokens[3].location.line, 2u);
  EXPECT_EQ(tokens[3].location.column, 3u);
}

TEST(Lexer, CompoundAssignIsTwoTokens) {
  check_tokens("x += 1", {
                             {TokenKind::Identifier, "x"},
                             {TokenKind::OpAdd, "+"},
                             {TokenKind::OpAssign, "="},
                             {TokenKind::IntLiteral, "1"},
                         });
}

TEST(Lexer, ErrorUnrecognizedCharacter) {
  check_error("let x = @", "unrecognized character '@'", 1, 9);
}

TEST(Lexer, ErrorUnterminatedString) {
  check_error("\"hello", "unterminated string literal", 1, 1);
}

TEST(Lexer, ErrorMultilineString) {
  check_error("\"hello\nworld\"", "cannot span multiple lines", 1, 1);
}

TEST(Lexer, ErrorUnknownEscape) {
  check_error("\"\\q\"", "unknown escape sequence", 1, 2);
}

TEST(Lexer, ErrorInvalidHex) { check_error("0x", "expected hex digit"); }

TEST(Lexer, ErrorInvalidBinaryDigit) {
  check_error("0b2", "invalid binary digit");
}

TEST(Lexer, ErrorTrailingSeparator) {
  check_error("1'", "trailing digit separator");
}

TEST(Lexer, ErrorInvalidSuffix) {
  check_error("1foo", "invalid literal suffix");
}

TEST(Lexer, ErrorIntegerSuffixOnFloat) {
  check_error("1.0i32", "integer suffix");
}

TEST(Lexer, ErrorMissingExponentDigit) {
  check_error("1e", "expected exponent digit");
}
