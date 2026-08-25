#pragma once

#include "lexer/token.hh"

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace xiaoyu {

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

enum class UnOp { Neg, Not, Tilde, Backtick };

struct Type {
  SourceLocation location;
  std::vector<TokenKind> prefixes;
  enum class Kind { Primitive, Named, Array } kind = Kind::Named;
  TokenKind primitive = TokenKind::Identifier;
  std::string name;
  std::unique_ptr<Type> array_elem;
};

struct Expr {
  struct Literal {
    TokenKind kind = TokenKind::Identifier;
    std::string lexeme;
  };
  struct Binary {
    BinOp op = BinOp::Add;
    std::unique_ptr<Expr> left;
    std::unique_ptr<Expr> right;
  };
  struct Unary {
    UnOp op = UnOp::Neg;
    std::unique_ptr<Expr> expr;
  };
  struct Ternary {
    std::unique_ptr<Expr> cond;
    std::unique_ptr<Expr> then_expr;
    std::unique_ptr<Expr> else_expr;
  };
  struct Call {
    std::unique_ptr<Expr> callee;
    std::vector<Expr> args;
    bool juxtaposition = false;
  };
  struct Index {
    std::unique_ptr<Expr> base;
    std::unique_ptr<Expr> index;
  };
  struct Field {
    std::unique_ptr<Expr> base;
    std::string name;
  };
  struct As {
    std::unique_ptr<Expr> expr;
    Type type;
  };
  struct StructLit {
    std::string name;
    std::vector<Expr> fields;
  };
  struct ArrayLit {
    std::vector<Expr> elems;
  };

  SourceLocation location;
  std::variant<Literal, Binary, Unary, Ternary, Call, Index, Field, As,
               StructLit, ArrayLit>
      data;

  Expr();
  Expr(Expr &&) noexcept;
  Expr &operator=(Expr &&) noexcept;
  ~Expr();
  Expr(const Expr &) = delete;
  Expr &operator=(const Expr &) = delete;
};

struct Block;

struct Stmt {
  struct Let {
    bool mut = false;
    std::string name;
    std::optional<Type> type;
    std::optional<Expr> init;
  };
  struct If {
    Expr cond;
    std::unique_ptr<Block> then_block;
    std::vector<std::pair<Expr, std::unique_ptr<Block>>> elifs;
    std::unique_ptr<Block> else_block;
  };
  struct Loop {
    std::optional<Expr> until;
    std::unique_ptr<Block> body;
  };
  struct MatchArm {
    std::string name;
    std::unique_ptr<Block> body;
  };
  struct Match {
    Expr expr;
    std::vector<MatchArm> arms;
  };
  struct Return {
    std::optional<Expr> expr;
  };
  struct Break {};
  struct Continue {};
  struct Nested {
    std::unique_ptr<Block> block;
  };
  struct ExprStmt {
    Expr expr;
  };

  SourceLocation location;
  std::variant<Let, If, Loop, Match, Return, Break, Continue, Nested, ExprStmt>
      data;

  Stmt();
  Stmt(Stmt &&) noexcept;
  Stmt &operator=(Stmt &&) noexcept;
  ~Stmt();
  Stmt(const Stmt &) = delete;
  Stmt &operator=(const Stmt &) = delete;
};

struct Block {
  SourceLocation location;
  std::vector<Stmt> items;
};

struct Import {
  std::vector<std::string> path;
  SourceLocation location;
};

struct FieldDecl {
  std::string name;
  Type type;
  SourceLocation location;
};

struct StructDecl {
  std::string name;
  std::vector<FieldDecl> fields;
  SourceLocation location;
};

struct EnumDecl {
  std::string name;
  std::vector<std::string> variants;
  SourceLocation location;
};

struct Param {
  std::string name;
  Type type;
  SourceLocation location;
};

struct FunDecl {
  std::string name;
  std::vector<Param> params;
  bool has_parens = false;
  std::optional<Type> return_type;
  Block body;
  SourceLocation location;
};

using Item = std::variant<Import, StructDecl, EnumDecl, FunDecl>;

struct Program {
  std::vector<Item> items;
};

} // namespace xiaoyu
