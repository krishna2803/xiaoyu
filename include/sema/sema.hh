// semantic analysis

#pragma once

#include "parser/ast.hh"
#include "sema/types.hh"
#include "utils/diagnostic.hh"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <variant>
#include <vector>

namespace xiaoyu {

// type checks the program and annotates the ast for codegen
class Sema {
public:
  Sema(TypeContext &types, std::string_view filename);

  std::vector<Diagnostic> check(Program &program);

private:
  using Global = std::variant<FunDecl *, StructDecl *, EnumDecl *>;

  enum class Place { None, Immutable, Mutable };

  // per loop, so a loop without break counts as returning
  struct Loop {
    bool has_break = false;
  };

  // the function being checked
  struct Function {
    const Type *result = nullptr;
    std::size_t scope_base = 0;
    std::vector<Loop> loops;
  };

  // a struct declaration and its type while they get defined
  struct StructEntry {
    StructDecl *decl = nullptr;
    Type *type = nullptr;
  };

  void check_import(const Import &import);
  void declare_type(StructDecl &decl, std::vector<StructEntry> &structs);
  void declare_type(EnumDecl &decl);
  void define_struct(const StructEntry &entry);
  void check_struct_cycles(const std::vector<StructEntry> &structs);
  void declare_function(FunDecl &fun);
  const Type *resolve_signature(FunDecl &fun);
  void check_function(FunDecl &fun);
  const Type *resolve_type(const TypeExpr &type, bool allow_unsized = false);
  bool declare_global(const std::string &name, Global global,
                      SourceLocation location);

  bool check_block(Block &block);
  bool check_stmt(Stmt &stmt);
  bool check_stmt(Stmt &stmt, Stmt::Let &node);
  bool check_stmt(Stmt &stmt, Stmt::If &node);
  bool check_stmt(Stmt &stmt, Stmt::Loop &node);
  bool check_stmt(Stmt &stmt, Stmt::Match &node);
  bool check_stmt(Stmt &stmt, Stmt::Return &node);
  bool check_stmt(Stmt &stmt, Stmt::Break &node);
  bool check_stmt(Stmt &stmt, Stmt::Continue &node);
  bool check_stmt(Stmt &stmt, Stmt::Nested &node);
  bool check_stmt(Stmt &stmt, Stmt::Free &node);
  bool check_stmt(Stmt &stmt, Stmt::ExprStmt &node);
  bool check_match_arm(Stmt::MatchArm &arm, const Type *scrutinee);
  void check_condition(Expr &expr);

  const Type *check_expr(Expr &expr, const Type *expected = nullptr);
  const Type *check(Expr &expr, Expr::Literal &node, const Type *expected);
  const Type *check(Expr &expr, Expr::Name &node, const Type *expected);
  const Type *check(Expr &expr, Expr::Binary &node, const Type *expected);
  const Type *check(Expr &expr, Expr::Unary &node, const Type *expected);
  const Type *check(Expr &expr, Expr::Ternary &node, const Type *expected);
  const Type *check(Expr &expr, Expr::Call &node, const Type *expected);
  const Type *check(Expr &expr, Expr::Index &node, const Type *expected);
  const Type *check(Expr &expr, Expr::Field &node, const Type *expected);
  const Type *check(Expr &expr, Expr::As &node, const Type *expected);
  const Type *check(Expr &expr, Expr::StructLit &node, const Type *expected);
  const Type *check(Expr &expr, Expr::ArrayLit &node, const Type *expected);
  const Type *check(Expr &expr, Expr::New &node, const Type *expected);
  const Type *check(Expr &expr, Expr::Lambda &node, const Type *expected);

  const Type *check_int_literal(Expr &expr, Expr::Literal &node,
                                const Type *expected, bool negated);
  const Type *check_assignment(Expr &expr, Expr::Binary &node);
  const Type *check_operands(Expr &left, Expr &right, const Type *expected);
  const Type *check_builtin(Expr &expr, Expr::Call &node, Builtin builtin);
  void check_struct_fields(Expr &expr, std::vector<Expr> &fields,
                           const Type *type);
  std::optional<Builtin> builtin_callee(Expr &callee);

  bool require(Expr &expr, const Type *target);
  bool is_assignable(const Type *from, const Type *to) const;
  bool is_flexible(const Expr &expr) const;
  const Type *unify_refs(const Type *a, const Type *b);
  Place place_of(const Expr &expr, const Variable **root) const;
  bool require_writable(Expr &expr, std::string_view action);

  void push_scope();
  void pop_scope();
  void declare_variable(Variable &var);
  Expr::Name::Target lookup(const std::string &name, SourceLocation location);
  bool is_shadowed(const std::string &name) const;
  const Global *find_global(const std::string &name) const;

  void error(SourceLocation location, std::string message);

  TypeContext &types_;
  std::string filename_;
  std::vector<Diagnostic> errors_;
  std::unordered_map<std::string, Global> globals_;
  std::vector<std::unordered_map<std::string, const Variable *>> scopes_;
  std::vector<Function> functions_;
  bool io_imported_ = false;
};

} // namespace xiaoyu
