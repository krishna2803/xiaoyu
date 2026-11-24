// token kinds and the keyword table. a new keyword means touching the enum,
// kKeywords and to_string, will have to see if that can be one list

#pragma once

#include "utils/location.hh"

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace xiaoyu {

// every token xiaoyu has
enum class TokenKind {
  Eof,
  Identifier,
  IntLiteral,
  FloatLiteral,
  StringLiteral,
  CharLiteral,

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
  KwNew,
  KwFree,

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

// one token with its text and where it starts
struct Token {
  TokenKind kind = TokenKind::Eof;
  std::string lexeme;
  SourceLocation location;
  bool space_before = false;
};

inline constexpr std::array<std::pair<std::string_view, TokenKind>, 35>
    kKeywords{{
        {"bool", TokenKind::KwBool},     {"break", TokenKind::KwBreak},
        {"byte", TokenKind::KwByte},     {"continue", TokenKind::KwContinue},
        {"else", TokenKind::KwElse},     {"enum", TokenKind::KwEnum},
        {"f32", TokenKind::KwF32},       {"f64", TokenKind::KwF64},
        {"false", TokenKind::KwFalse},   {"free", TokenKind::KwFree},
        {"fun", TokenKind::KwFun},       {"i16", TokenKind::KwI16},
        {"i32", TokenKind::KwI32},       {"i64", TokenKind::KwI64},
        {"i8", TokenKind::KwI8},         {"if", TokenKind::KwIf},
        {"import", TokenKind::KwImport}, {"isize", TokenKind::KwIsize},
        {"let", TokenKind::KwLet},       {"loop", TokenKind::KwLoop},
        {"match", TokenKind::KwMatch},   {"mut", TokenKind::KwMut},
        {"new", TokenKind::KwNew},       {"nil", TokenKind::KwNil},
        {"opt", TokenKind::KwOpt},       {"ref", TokenKind::KwRef},
        {"return", TokenKind::KwReturn}, {"struct", TokenKind::KwStruct},
        {"true", TokenKind::KwTrue},     {"u16", TokenKind::KwU16},
        {"u32", TokenKind::KwU32},       {"u64", TokenKind::KwU64},
        {"u8", TokenKind::KwU8},         {"until", TokenKind::KwUntil},
        {"usize", TokenKind::KwUsize},
    }};

constexpr std::optional<TokenKind> keyword_kind(std::string_view ident) {
  for (auto [spelling, kind] : kKeywords) {
    if (spelling == ident) {
      return kind;
    }
  }
  return std::nullopt;
}

// name of a token kind for the token table and error messages
constexpr std::string_view to_string(TokenKind kind) {
  switch (kind) {
  case TokenKind::Eof:
    return "eof";
  case TokenKind::Identifier:
    return "identifier";
  case TokenKind::IntLiteral:
    return "int_literal";
  case TokenKind::FloatLiteral:
    return "float_literal";
  case TokenKind::StringLiteral:
    return "string_literal";
  case TokenKind::CharLiteral:
    return "char_literal";
  case TokenKind::KwI8:
    return "i8";
  case TokenKind::KwI16:
    return "i16";
  case TokenKind::KwI32:
    return "i32";
  case TokenKind::KwI64:
    return "i64";
  case TokenKind::KwU8:
    return "u8";
  case TokenKind::KwU16:
    return "u16";
  case TokenKind::KwU32:
    return "u32";
  case TokenKind::KwU64:
    return "u64";
  case TokenKind::KwF32:
    return "f32";
  case TokenKind::KwF64:
    return "f64";
  case TokenKind::KwBool:
    return "bool";
  case TokenKind::KwIsize:
    return "isize";
  case TokenKind::KwUsize:
    return "usize";
  case TokenKind::KwByte:
    return "byte";
  case TokenKind::KwLet:
    return "let";
  case TokenKind::KwMut:
    return "mut";
  case TokenKind::KwRef:
    return "ref";
  case TokenKind::KwOpt:
    return "opt";
  case TokenKind::KwFun:
    return "fun";
  case TokenKind::KwReturn:
    return "return";
  case TokenKind::KwIf:
    return "if";
  case TokenKind::KwElse:
    return "else";
  case TokenKind::KwNil:
    return "nil";
  case TokenKind::KwMatch:
    return "match";
  case TokenKind::KwBreak:
    return "break";
  case TokenKind::KwContinue:
    return "continue";
  case TokenKind::KwLoop:
    return "loop";
  case TokenKind::KwUntil:
    return "until";
  case TokenKind::KwEnum:
    return "enum";
  case TokenKind::KwImport:
    return "import";
  case TokenKind::KwTrue:
    return "true";
  case TokenKind::KwFalse:
    return "false";
  case TokenKind::KwStruct:
    return "struct";
  case TokenKind::KwNew:
    return "new";
  case TokenKind::KwFree:
    return "free";
  case TokenKind::OpArrow:
    return "op arrow";
  case TokenKind::OpPeriod:
    return "op period";
  case TokenKind::OpQuestion:
    return "op question";
  case TokenKind::OpAssign:
    return "op assign";
  case TokenKind::OpAdd:
    return "op add";
  case TokenKind::OpSub:
    return "op sub";
  case TokenKind::OpMul:
    return "op mul";
  case TokenKind::OpDiv:
    return "op div";
  case TokenKind::OpMod:
    return "op mod";
  case TokenKind::OpAnd:
    return "op and";
  case TokenKind::OpOr:
    return "op or";
  case TokenKind::OpNot:
    return "op not";
  case TokenKind::OpEq:
    return "op eq";
  case TokenKind::OpNeq:
    return "op neq";
  case TokenKind::OpGt:
    return "op gt";
  case TokenKind::OpLt:
    return "op lt";
  case TokenKind::OpGeq:
    return "op geq";
  case TokenKind::OpLeq:
    return "op leq";
  case TokenKind::OpAmp:
    return "op amp";
  case TokenKind::OpPipe:
    return "op pipe";
  case TokenKind::OpCaret:
    return "op caret";
  case TokenKind::OpTilde:
    return "op tilde";
  case TokenKind::OpLShift:
    return "op lshift";
  case TokenKind::OpRShift:
    return "op rshift";
  case TokenKind::OpComma:
    return "op comma";
  case TokenKind::OpSemicolon:
    return "op semicolon";
  case TokenKind::OpColon:
    return "op colon";
  case TokenKind::OpLParen:
    return "op lparen";
  case TokenKind::OpRParen:
    return "op rparen";
  case TokenKind::OpLCurl:
    return "op lcurl";
  case TokenKind::OpRCurl:
    return "op rcurl";
  case TokenKind::OpLSquare:
    return "op lsquare";
  case TokenKind::OpRSquare:
    return "op rsquare";
  case TokenKind::OpBacktick:
    return "op backtick";
  }
  return "unknown";
}

} // namespace xiaoyu
