#include "lexer/lexer.hh"
#include "lexer/literal.hh"
#include "lexer/token.hh"

#include <gtest/gtest.h>

#include <string>
#include <string_view>
#include <vector>

using xiaoyu::keyword_kind;
using xiaoyu::kKeywords;
using xiaoyu::Lexer;
using xiaoyu::to_string;
using xiaoyu::Token;
using xiaoyu::TokenKind;

static_assert(keyword_kind("fun") == TokenKind::KwFun);
static_assert(keyword_kind("let") == TokenKind::KwLet);
static_assert(!keyword_kind("letter"));
static_assert(!keyword_kind("funny"));
static_assert(!keyword_kind("i128"));
static_assert(to_string(TokenKind::OpArrow) == "op arrow");
static_assert(to_string(TokenKind::KwByte) == "byte");
static_assert(kKeywords.size() == 35);
static_assert(keyword_kind("new") == TokenKind::KwNew);
static_assert(keyword_kind("free") == TokenKind::KwFree);

namespace {

// kind and text a test expects for one token
struct Expect {
  TokenKind kind;
  std::string_view lexeme;
};

void check_tokens(std::string_view source,
                  const std::vector<Expect> &expected) {
  auto result = Lexer(source, "test.xy").tokenize();
  ASSERT_TRUE(result.errors.empty())
      << (result.errors.empty() ? "" : result.errors.front().format());
  ASSERT_EQ(result.tokens.size(), expected.size());
  for (std::size_t i = 0; i < expected.size(); ++i) {
    EXPECT_EQ(result.tokens[i].kind, expected[i].kind) << "index " << i;
    EXPECT_EQ(result.tokens[i].lexeme, expected[i].lexeme) << "index " << i;
  }
}

void check_error(std::string_view source, std::string_view contains,
                 std::uint32_t line = 0, std::uint32_t column = 0) {
  auto result = Lexer(source, "test.xy").tokenize();
  ASSERT_FALSE(result.errors.empty()) << "expected a lex error";
  const xiaoyu::Diagnostic *match = nullptr;
  for (const auto &error : result.errors) {
    if (error.format().find(std::string(contains)) != std::string::npos) {
      match = &error;
      break;
    }
  }
  ASSERT_NE(match, nullptr) << result.errors.front().format();
  if (line != 0) {
    EXPECT_EQ(match->location.line, line);
  }
  if (column != 0) {
    EXPECT_EQ(match->location.column, column);
  }
}

} // namespace

TEST(Token, KeywordSpellingsMatchNames) {
  for (auto [spelling, kind] : kKeywords) {
    EXPECT_EQ(to_string(kind), spelling);
    EXPECT_EQ(keyword_kind(spelling), kind);
  }
}

TEST(Lexer, EmptyInput) {
  check_tokens("", {});
  check_tokens("   \n\t  ", {});
  check_tokens("// only a comment", {});
  check_tokens("// no newline at eof", {});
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
  std::string source;
  std::vector<Expect> expected;
  expected.reserve(kKeywords.size());
  for (auto [spelling, kind] : kKeywords) {
    if (!source.empty()) {
      source += ' ';
    }
    source += spelling;
    expected.push_back({kind, spelling});
  }
  check_tokens(source, expected);
}

TEST(Lexer, KeywordPrefixesStayIdentifiers) {
  check_tokens("letter funny iffy returner bytes i128 u128",
               {
                   {TokenKind::Identifier, "letter"},
                   {TokenKind::Identifier, "funny"},
                   {TokenKind::Identifier, "iffy"},
                   {TokenKind::Identifier, "returner"},
                   {TokenKind::Identifier, "bytes"},
                   {TokenKind::Identifier, "i128"},
                   {TokenKind::Identifier, "u128"},
               });
}

TEST(Lexer, MaximalMunch) {
  check_tokens("=== !== <<< >>> &&& ||| ->>", {
                                                  {TokenKind::OpEq, "=="},
                                                  {TokenKind::OpAssign, "="},
                                                  {TokenKind::OpNeq, "!="},
                                                  {TokenKind::OpAssign, "="},
                                                  {TokenKind::OpLShift, "<<"},
                                                  {TokenKind::OpLt, "<"},
                                                  {TokenKind::OpRShift, ">>"},
                                                  {TokenKind::OpGt, ">"},
                                                  {TokenKind::OpAnd, "&&"},
                                                  {TokenKind::OpAmp, "&"},
                                                  {TokenKind::OpOr, "||"},
                                                  {TokenKind::OpPipe, "|"},
                                                  {TokenKind::OpArrow, "->"},
                                                  {TokenKind::OpGt, ">"},
                                              });
}

TEST(Lexer, PunctuationAndBacktick) {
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

TEST(Lexer, IntegerLiterals) {
  check_tokens("69 1'000'000 0x2A 0o52 0b101 0 08 42i32 7u8 1isize 0xFF'AAu64 "
               "0b1010'0001 0o77i8",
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
                   {TokenKind::IntLiteral, "0xFF'AAu64"},
                   {TokenKind::IntLiteral, "0b1010'0001"},
                   {TokenKind::IntLiteral, "0o77i8"},
               });
}

TEST(Lexer, FloatLiterals) {
  check_tokens("1.0 1. 1e4 1.5e-4 1e+4 1e-4 1f32 2.5f64 0.5 1.e4 1.f32",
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
                   {TokenKind::FloatLiteral, "1.e4"},
                   {TokenKind::FloatLiteral, "1.f32"},
               });
}

TEST(Lexer, TrailingDotVsFieldAccess) {
  check_tokens("1.foo .5 1.;", {
                                   {TokenKind::IntLiteral, "1"},
                                   {TokenKind::OpPeriod, "."},
                                   {TokenKind::Identifier, "foo"},
                                   {TokenKind::OpPeriod, "."},
                                   {TokenKind::IntLiteral, "5"},
                                   {TokenKind::FloatLiteral, "1."},
                                   {TokenKind::OpSemicolon, ";"},
                               });
}

TEST(Lexer, LineCommentAndSlashStar) {
  check_tokens("let x // rest\n= 1 /* keep",
               {
                   {TokenKind::KwLet, "let"},
                   {TokenKind::Identifier, "x"},
                   {TokenKind::OpAssign, "="},
                   {TokenKind::IntLiteral, "1"},
                   {TokenKind::OpDiv, "/"},
                   {TokenKind::OpMul, "*"},
                   {TokenKind::Identifier, "keep"},
               });
}

TEST(Lexer, Strings) {
  check_tokens(R"("" "hello\n\t\\\"\0" "a""b")",
               {
                   {TokenKind::StringLiteral, "\"\""},
                   {TokenKind::StringLiteral, "\"hello\\n\\t\\\\\\\"\\0\""},
                   {TokenKind::StringLiteral, "\"a\""},
                   {TokenKind::StringLiteral, "\"b\""},
               });
}

TEST(Lexer, CharLiterals) {
  check_tokens(R"('A' 'z' ' ' '\n' '\'' '\\' '"' '\0')",
               {
                   {TokenKind::CharLiteral, "'A'"},
                   {TokenKind::CharLiteral, "'z'"},
                   {TokenKind::CharLiteral, "' '"},
                   {TokenKind::CharLiteral, R"('\n')"},
                   {TokenKind::CharLiteral, R"('\'')"},
                   {TokenKind::CharLiteral, R"('\\')"},
                   {TokenKind::CharLiteral, R"('"')"},
                   {TokenKind::CharLiteral, R"('\0')"},
               });
}

TEST(Lexer, DigitSeparatorIsNotACharLiteral) {
  check_tokens("1'000 'a'", {
                                {TokenKind::IntLiteral, "1'000"},
                                {TokenKind::CharLiteral, "'a'"},
                            });
}

TEST(Lexer, CharLiteralDecodes) {
  EXPECT_EQ(xiaoyu::decode_char_literal("'A'"), 'A');
  EXPECT_EQ(xiaoyu::decode_char_literal(R"('\n')"), '\n');
  EXPECT_EQ(xiaoyu::decode_char_literal(R"('\'')"), '\'');
  EXPECT_EQ(xiaoyu::decode_char_literal(R"('\0')"), 0);
}

TEST(Lexer, ErrorEmptyCharLiteral) {
  check_error("''", "empty character literal", 1, 1);
}

TEST(Lexer, ErrorCharLiteralWithTwoCharacters) {
  check_error("'ab'", "exactly one character", 1, 1);
}

TEST(Lexer, ErrorUnterminatedCharLiteral) {
  check_error("'a\nb", "unterminated character literal", 1, 1);
}

TEST(Lexer, ErrorNonAsciiCharLiteral) {
  check_error("'小'", "must be ASCII", 1, 1);
}

TEST(Lexer, ErrorUnknownEscapeInCharLiteral) {
  check_error(R"('\q')", "unknown escape sequence '\\q'", 1, 2);
}

TEST(Lexer, CrlfIsOneNewline) {
  auto result = Lexer("let\r\nx", "test.xy").tokenize();
  ASSERT_TRUE(result.errors.empty());
  ASSERT_EQ(result.tokens.size(), 2u);
  EXPECT_EQ(result.tokens[0].location.line, 1u);
  EXPECT_EQ(result.tokens[1].location.line, 2u);
  EXPECT_EQ(result.tokens[1].location.column, 1u);
}

TEST(Lexer, Locations) {
  auto result = Lexer("let x\n= 1", "test.xy").tokenize();
  ASSERT_TRUE(result.errors.empty());
  ASSERT_EQ(result.tokens.size(), 4u);
  EXPECT_EQ(result.tokens[0].location.line, 1u);
  EXPECT_EQ(result.tokens[0].location.column, 1u);
  EXPECT_EQ(result.tokens[1].location.line, 1u);
  EXPECT_EQ(result.tokens[1].location.column, 5u);
  EXPECT_EQ(result.tokens[2].location.line, 2u);
  EXPECT_EQ(result.tokens[2].location.column, 1u);
  EXPECT_EQ(result.tokens[3].location.line, 2u);
  EXPECT_EQ(result.tokens[3].location.column, 3u);
}

TEST(Lexer, CompoundAssignIsTwoTokens) {
  check_tokens("x += 1", {
                             {TokenKind::Identifier, "x"},
                             {TokenKind::OpAdd, "+"},
                             {TokenKind::OpAssign, "="},
                             {TokenKind::IntLiteral, "1"},
                         });
}

TEST(Lexer, XiaoyuSnippet) {
  check_tokens("struct node { val: i32; left: opt ref node; }",
               {
                   {TokenKind::KwStruct, "struct"},
                   {TokenKind::Identifier, "node"},
                   {TokenKind::OpLCurl, "{"},
                   {TokenKind::Identifier, "val"},
                   {TokenKind::OpColon, ":"},
                   {TokenKind::KwI32, "i32"},
                   {TokenKind::OpSemicolon, ";"},
                   {TokenKind::Identifier, "left"},
                   {TokenKind::OpColon, ":"},
                   {TokenKind::KwOpt, "opt"},
                   {TokenKind::KwRef, "ref"},
                   {TokenKind::Identifier, "node"},
                   {TokenKind::OpSemicolon, ";"},
                   {TokenKind::OpRCurl, "}"},
               });
}

TEST(Lexer, ErrorUnrecognizedCharacter) {
  check_error("let x = @", "unrecognized character '@'", 1, 9);
}

TEST(Lexer, ErrorDollarSign) {
  check_error("let x = $1", "unrecognized character '$'");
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

TEST(Lexer, ErrorInvalidOctalDigit) {
  check_error("0o8", "invalid octal digit");
}

TEST(Lexer, ErrorTrailingSeparator) {
  check_error("1'", "trailing digit separator");
}

TEST(Lexer, ErrorConsecutiveSeparators) {
  check_error("1''0", "invalid digit separator");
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

TEST(Lexer, ErrorMissingSignedExponentDigit) {
  check_error("1e+", "expected exponent digit");
}

TEST(Lexer, ErrorNonAsciiCharacterIsReportedOnce) {
  auto result = Lexer("let 小 = 1", "test.xy").tokenize();
  ASSERT_EQ(result.errors.size(), 1u);
  EXPECT_NE(result.errors[0].format().find("unrecognized character U+5C0F"),
            std::string::npos);
  ASSERT_EQ(result.tokens.size(), 3u);
  EXPECT_EQ(result.tokens[1].kind, TokenKind::OpAssign);
}

TEST(Lexer, ErrorInvalidUtf8Byte) {
  check_error("\x80", "invalid byte 0x80", 1, 1);
}

TEST(Lexer, RecordsWhitespaceBeforeTokens) {
  auto result = Lexer("f(x) f (x)", "test.xy").tokenize();
  ASSERT_TRUE(result.errors.empty());
  ASSERT_EQ(result.tokens.size(), 8u);
  EXPECT_FALSE(result.tokens[1].space_before);
  EXPECT_TRUE(result.tokens[4].space_before);
  EXPECT_TRUE(result.tokens[5].space_before);
}

TEST(Lexer, ReportsAllErrors) {
  auto result =
      Lexer("let x = @\nlet y = $\nlet z = 0x\n", "test.xy").tokenize();
  ASSERT_EQ(result.errors.size(), 3u);
  EXPECT_NE(result.errors[0].format().find("unrecognized character '@'"),
            std::string::npos);
  EXPECT_NE(result.errors[1].format().find("unrecognized character '$'"),
            std::string::npos);
  EXPECT_NE(result.errors[2].format().find("expected hex digit"),
            std::string::npos);
}
