// recursive descent parser, roughly one method per grammar rule

#pragma once

#include "lexer/token.hh"
#include "parser/ast.hh"
#include "utils/diagnostic.hh"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace xiaoyu {

// the tree plus every syntax error
struct ParseResult {
  Program program;
  std::vector<Diagnostic> errors;
};

// recursive descent, one parse_ function per grammar rule
class Parser {
public:
  Parser(const std::vector<Token> &tokens, std::string_view filename);

  ParseResult parse();

private:
  bool is_at_end() const;
  const Token &peek(std::size_t ahead = 0) const;
  Token advance();
  bool check(TokenKind kind) const;
  bool match(TokenKind kind);
  bool expect(TokenKind kind, std::string_view what);
  bool at_item_start() const;

  void set_error(std::string message);
  void end_statement();
  void synchronize_item();
  void synchronize_stmt();

  std::optional<Item> parse_item();
  Import parse_import();
  StructDecl parse_struct();
  EnumDecl parse_enum();
  FunDecl parse_fun();
  void parse_params(FunDecl &fun);
  Param parse_param();
  TypeExpr parse_type();
  Block parse_block();
  Stmt parse_block_item();
  Stmt parse_let();
  Stmt parse_statement();
  Stmt parse_if();
  Stmt parse_loop();
  Stmt parse_match();
  Stmt parse_return();
  Stmt parse_free();

  Expr parse_expr();
  Expr parse_assign();
  Expr parse_ternary();
  Expr parse_or();
  Expr parse_and();
  Expr parse_bit_or();
  Expr parse_bit_xor();
  Expr parse_bit_and();
  Expr parse_equality();
  Expr parse_rel();
  Expr parse_shift();
  Expr parse_add();
  Expr parse_mul();
  Expr parse_as();
  Expr parse_unary();
  Expr parse_postfix();
  Expr parse_postfix_core();
  Expr parse_primary();
  Expr parse_new();
  Expr parse_lambda();
  std::vector<Expr> parse_arg_list();
  std::vector<Expr> parse_comma_exprs(TokenKind close);

  bool can_juxtapose() const;
  bool reject_increment();
  std::optional<BinOp> compound_assign() const;

  const std::vector<Token> *tokens_ = nullptr;
  std::string filename_;
  std::size_t current_ = 0;
  Token eof_{};
  bool panic_ = false;
  std::vector<Diagnostic> errors_;
};

} // namespace xiaoyu
