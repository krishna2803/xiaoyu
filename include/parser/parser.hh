#pragma once

#include "lexer/token.hh"
#include "parser/ast.hh"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace xiaoyu {

struct ParseError {
  std::string filename;
  SourceLocation location;
  std::string message;

  std::string format() const;
};

struct ParseResult {
  Program program;
  std::vector<ParseError> errors;
};

class Parser {
public:
  Parser(const std::vector<Token> &tokens, std::string_view filename);

  ParseResult parse();

private:
  bool is_at_end() const;
  const Token &peek(std::size_t ahead = 0) const;
  const Token &previous() const;
  Token advance();
  bool check(TokenKind kind) const;
  bool match(TokenKind kind);
  bool expect(TokenKind kind, std::string_view what);

  void set_error(std::string message);
  void synchronize_item();
  void synchronize_stmt();

  Item parse_item();
  Import parse_import();
  StructDecl parse_struct();
  EnumDecl parse_enum();
  FunDecl parse_fun();
  Param parse_param();
  Type parse_type();
  Block parse_block();
  Stmt parse_block_item();
  Stmt parse_let();
  Stmt parse_statement();
  Stmt parse_if();
  Stmt parse_loop();
  Stmt parse_match();
  Stmt parse_return();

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
  Expr parse_unary();
  Expr parse_as();
  Expr parse_postfix();
  Expr parse_postfix_core();
  Expr parse_primary();
  std::vector<Expr> parse_arg_list();
  std::vector<Expr> parse_comma_exprs();

  bool can_juxtapose() const;
  std::optional<BinOp> compound_assign() const;

  const std::vector<Token> *tokens_ = nullptr;
  std::string filename_;
  std::size_t current_ = 0;
  Token eof_{};
  Token previous_{};
  std::vector<ParseError> errors_;
};

void print_parse_errors(const std::vector<ParseError> &errors);

} // namespace xiaoyu
