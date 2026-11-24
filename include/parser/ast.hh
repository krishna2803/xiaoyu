// the ast. sema writes types and resolved names back into these nodes so it
// is not pure syntax anymore, might split that out later

#pragma once

#include "lexer/token.hh"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace xiaoyu {

struct Type;
struct FunDecl;
struct EnumDecl;

// binary operators, compound assignments included
enum class BinOp {
  Add,
  Sub,
  Mul,
  Div,
  Mod,
  BitAnd,
  BitOr,
  BitXor,
  Shl,
  Shr,
  Eq,
  Neq,
  Lt,
  Gt,
  Leq,
  Geq,
  And,
  Or,
  Assign,
  AddAssign,
  SubAssign,
  MulAssign,
  DivAssign,
  ModAssign,
  BitAndAssign,
  BitOrAssign,
  BitXorAssign,
  ShlAssign,
  ShrAssign,
};

constexpr bool is_assignment(BinOp op) {
  return op >= BinOp::Assign && op <= BinOp::ShrAssign;
}

constexpr bool is_comparison(BinOp op) {
  return op >= BinOp::Eq && op <= BinOp::Geq;
}

constexpr BinOp compound_base(BinOp op) {
  switch (op) {
  case BinOp::AddAssign:
    return BinOp::Add;
  case BinOp::SubAssign:
    return BinOp::Sub;
  case BinOp::MulAssign:
    return BinOp::Mul;
  case BinOp::DivAssign:
    return BinOp::Div;
  case BinOp::ModAssign:
    return BinOp::Mod;
  case BinOp::BitAndAssign:
    return BinOp::BitAnd;
  case BinOp::BitOrAssign:
    return BinOp::BitOr;
  case BinOp::BitXorAssign:
    return BinOp::BitXor;
  case BinOp::ShlAssign:
    return BinOp::Shl;
  case BinOp::ShrAssign:
    return BinOp::Shr;
  default:
    return op;
  }
}

// how an operator is written, for error messages
constexpr std::string_view spelling(BinOp op) {
  switch (op) {
  case BinOp::Add:
    return "+";
  case BinOp::Sub:
    return "-";
  case BinOp::Mul:
    return "*";
  case BinOp::Div:
    return "/";
  case BinOp::Mod:
    return "%";
  case BinOp::BitAnd:
    return "&";
  case BinOp::BitOr:
    return "|";
  case BinOp::BitXor:
    return "^";
  case BinOp::Shl:
    return "<<";
  case BinOp::Shr:
    return ">>";
  case BinOp::Eq:
    return "==";
  case BinOp::Neq:
    return "!=";
  case BinOp::Lt:
    return "<";
  case BinOp::Gt:
    return ">";
  case BinOp::Leq:
    return "<=";
  case BinOp::Geq:
    return ">=";
  case BinOp::And:
    return "&&";
  case BinOp::Or:
    return "||";
  case BinOp::Assign:
    return "=";
  case BinOp::AddAssign:
    return "+=";
  case BinOp::SubAssign:
    return "-=";
  case BinOp::MulAssign:
    return "*=";
  case BinOp::DivAssign:
    return "/=";
  case BinOp::ModAssign:
    return "%=";
  case BinOp::BitAndAssign:
    return "&=";
  case BinOp::BitOrAssign:
    return "|=";
  case BinOp::BitXorAssign:
    return "^=";
  case BinOp::ShlAssign:
    return "<<=";
  case BinOp::ShrAssign:
    return ">>=";
  }
  return "?";
}

enum class UnOp { Neg, Not, BitNot, Backtick, AddressOf, Deref };

enum class Builtin { Write, WriteLine, Read };

constexpr std::optional<Builtin> builtin_named(std::string_view name) {
  if (name == "cwrite") {
    return Builtin::Write;
  }
  if (name == "cwriteln") {
    return Builtin::WriteLine;
  }
  if (name == "cread") {
    return Builtin::Read;
  }
  return std::nullopt;
}

// a type as written in the source, resolved by sema
struct TypeExpr {
  enum class Kind { Primitive, Named, Array, Fun };

  SourceLocation location;
  Kind kind = Kind::Named;
  std::vector<TokenKind> prefixes;
  TokenKind primitive = TokenKind::Eof;
  std::string name;
  std::unique_ptr<TypeExpr> element;
  std::optional<Token> length;
  std::vector<TypeExpr> params;
  std::unique_ptr<TypeExpr> result;
};

// a local or parameter, sema fills in its type
struct Variable {
  std::string name;
  bool mut = false;
  SourceLocation location;
  const Type *type = nullptr;
};

// an expression, one of the node structs below plus its type after sema
struct Expr {
  // number, string, char, true/false or nil
  struct Literal {
    Token token;
    std::uint64_t int_value = 0;
    double float_value = 0.0;
    std::string string_value;
  };
  // a name, sema points it at what it refers to
  struct Name {
    using Target = std::variant<std::monostate, const Variable *,
                                const FunDecl *, const EnumDecl *, Builtin>;

    std::string name;
    Target target;
  };
  // a op b
  struct Binary {
    BinOp op = BinOp::Add;
    std::unique_ptr<Expr> left;
    std::unique_ptr<Expr> right;
  };
  // op a
  struct Unary {
    UnOp op = UnOp::Neg;
    std::unique_ptr<Expr> operand;
  };
  // c ? a : b
  struct Ternary {
    std::unique_ptr<Expr> cond;
    std::unique_ptr<Expr> then_expr;
    std::unique_ptr<Expr> else_expr;
  };
  // f(a, b) or f a b, builtin is set for cwrite and friends
  struct Call {
    std::unique_ptr<Expr> callee;
    std::vector<Expr> args;
    bool juxtaposition = false;
    std::optional<Builtin> builtin;
  };
  // a[i]
  struct Index {
    std::unique_ptr<Expr> base;
    std::unique_ptr<Expr> index;
  };
  // a.b, a struct field or an enum variant
  struct Field {
    enum class Kind { Unresolved, StructMember, EnumVariant, ModuleMember };

    std::unique_ptr<Expr> base;
    std::string name;
    Kind kind = Kind::Unresolved;
    std::uint32_t index = 0;
    bool through_ref = false;
    Builtin builtin = Builtin::Write;
  };
  // a as T
  struct As {
    std::unique_ptr<Expr> operand;
    TypeExpr type;
  };
  // mut name { a, b }
  struct StructLit {
    std::string name;
    std::vector<Expr> fields;
  };
  // [a, b, c]
  struct ArrayLit {
    std::vector<Expr> elements;
  };
  // new T, new [T; n] or new T { ... }
  struct New {
    TypeExpr type;
    std::unique_ptr<Expr> count;
    std::vector<Expr> fields;
    bool has_fields = false;
    const Type *allocated = nullptr;
  };
  // an anonymous fun, stored as a full FunDecl
  struct Lambda {
    std::unique_ptr<FunDecl> fun;
  };

  SourceLocation location;
  std::variant<Literal, Name, Binary, Unary, Ternary, Call, Index, Field, As,
               StructLit, ArrayLit, New, Lambda>
      data;
  const Type *type = nullptr;

  Expr();
  Expr(Expr &&) noexcept;
  Expr &operator=(Expr &&) noexcept;
  ~Expr();
  Expr(const Expr &) = delete;
  Expr &operator=(const Expr &) = delete;
};

struct Block;

// a statement, one of the node structs below
struct Stmt {
  // let [mut] name[: T] [= init];
  struct Let {
    Variable var;
    std::optional<TypeExpr> type;
    std::optional<Expr> init;
  };
  // one elif branch
  struct ElseIf {
    Expr cond;
    std::unique_ptr<Block> body;
  };
  // if / elif / else
  struct If {
    Expr cond;
    std::unique_ptr<Block> then_block;
    std::vector<ElseIf> elifs;
    std::unique_ptr<Block> else_block;
  };
  // loop or loop until c
  struct Loop {
    std::optional<Expr> until;
    std::unique_ptr<Block> body;
  };
  // one arm of a match, a value or _
  struct MatchArm {
    Token pattern;
    std::unique_ptr<Block> body;
    bool is_default = false;
    std::uint64_t value = 0;
  };
  // match value { arms }
  struct Match {
    Expr scrutinee;
    std::vector<MatchArm> arms;
  };
  // return [value];
  struct Return {
    std::optional<Expr> value;
  };
  struct Break {};
  struct Continue {};
  // a { block } on its own
  struct Nested {
    std::unique_ptr<Block> block;
  };
  // free pointer;
  struct Free {
    Expr pointer;
  };
  // an expression used as a statement
  struct ExprStmt {
    Expr expr;
  };

  SourceLocation location;
  std::variant<Let, If, Loop, Match, Return, Break, Continue, Nested, Free,
               ExprStmt>
      data;

  Stmt();
  Stmt(Stmt &&) noexcept;
  Stmt &operator=(Stmt &&) noexcept;
  ~Stmt();
  Stmt(const Stmt &) = delete;
  Stmt &operator=(const Stmt &) = delete;
};

// { statements }
struct Block {
  SourceLocation location;
  std::vector<Stmt> items;
};

// import a.b;
struct Import {
  std::vector<std::string> path;
  SourceLocation location;
};

// one field of a struct declaration
struct FieldDecl {
  std::string name;
  TypeExpr type;
  SourceLocation location;
};

// struct name { fields }
struct StructDecl {
  std::string name;
  std::vector<FieldDecl> fields;
  SourceLocation location;
  const Type *type = nullptr;
};

// one variant of an enum
struct EnumVariant {
  std::string name;
  SourceLocation location;
};

// enum name { variants }
struct EnumDecl {
  std::string name;
  std::vector<EnumVariant> variants;
  SourceLocation location;
  const Type *type = nullptr;
};

// one function parameter
struct Param {
  Variable var;
  TypeExpr type;
};

// a function, sema fills in its type
struct FunDecl {
  std::string name;
  std::vector<Param> params;
  bool has_parens = false;
  std::optional<TypeExpr> return_type;
  Block body;
  SourceLocation location;
  const Type *type = nullptr;
};

using Item = std::variant<Import, StructDecl, EnumDecl, FunDecl>;

// the whole file: imports, structs, enums and functions
struct Program {
  std::vector<Item> items;
};

} // namespace xiaoyu
