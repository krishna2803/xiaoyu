#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace xiaoyu {

struct SourceLocation {
  std::uint32_t line = 1;
  std::uint32_t column = 1;
};

enum class TokenKind {
  Eof,
  Identifier,
  IntLiteral,
  FloatLiteral,
  StringLiteral,

  KwI8,
  KwI16,
  KwI32,
  KwI64,
  KwU8,
  KwU16,
  KwU32,
  KwU64,
  KwF32,
  KwF64,
  KwBool,
  KwIsize,
  KwUsize,
  KwByte,
  KwLet,
  KwMut,
  KwRef,
  KwOpt,
  KwFun,
  KwReturn,
  KwIf,
  KwElse,
  KwNil,
  KwMatch,
  KwBreak,
  KwContinue,
  KwLoop,
  KwUntil,
  KwEnum,
  KwImport,
  KwTrue,
  KwFalse,
  KwStruct,

  OpArrow,
  OpPeriod,
  OpQuestion,
  OpAssign,
  OpAdd,
  OpSub,
  OpMul,
  OpDiv,
  OpMod,
  OpAnd,
  OpOr,
  OpNot,
  OpEq,
  OpNeq,
  OpGt,
  OpLt,
  OpGeq,
  OpLeq,
  OpAmp,
  OpPipe,
  OpCaret,
  OpTilde,
  OpLShift,
  OpRShift,
  OpComma,
  OpSemicolon,
  OpColon,
  OpLParen,
  OpRParen,
  OpLCurl,
  OpRCurl,
  OpLSquare,
  OpRSquare,
  OpBacktick,
};

struct Token {
  TokenKind kind = TokenKind::Eof;
  std::string lexeme;
  SourceLocation location;
};

std::string_view to_string(TokenKind kind);
std::optional<TokenKind> keyword_kind(std::string_view ident);

} // namespace xiaoyu
