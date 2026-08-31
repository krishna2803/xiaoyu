#include "parser/parser.hh"
#include "utils/colours.hh"

#include <format>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace xiaoyu {
namespace {

constexpr bool is_primitive_type(TokenKind kind) {
  switch (kind) {
  case TokenKind::KwI8:
  case TokenKind::KwI16:
  case TokenKind::KwI32:
  case TokenKind::KwI64:
  case TokenKind::KwU8:
  case TokenKind::KwU16:
  case TokenKind::KwU32:
  case TokenKind::KwU64:
  case TokenKind::KwF32:
  case TokenKind::KwF64:
  case TokenKind::KwBool:
  case TokenKind::KwIsize:
  case TokenKind::KwUsize:
  case TokenKind::KwByte:
    return true;
  default:
    return false;
  }
}

Expr make_literal(const Token &token) {
  Expr expr;
  expr.location = token.location;
  expr.data = Expr::Literal{token.kind, token.lexeme};
  return expr;
}

Expr make_binary(BinOp op, Expr left, Expr right) {
  Expr expr;
  expr.location = left.location;
  expr.data = Expr::Binary{
      op,
      std::make_unique<Expr>(std::move(left)),
      std::make_unique<Expr>(std::move(right)),
  };
  return expr;
}

Expr make_unary(UnOp op, Expr inner, SourceLocation location) {
  Expr expr;
  expr.location = location;
  expr.data = Expr::Unary{op, std::make_unique<Expr>(std::move(inner))};
  return expr;
}

} // namespace

std::string ParseError::format() const {
  return std::format("{}:{}:{}: error: {}", filename, location.line,
                     location.column, message);
}

Parser::Parser(const std::vector<Token> &tokens, std::string_view filename)
    : tokens_(&tokens), filename_(filename) {
  eof_.kind = TokenKind::Eof;
  if (!tokens.empty()) {
    eof_.location = tokens.back().location;
  }
}

bool Parser::is_at_end() const { return peek().kind == TokenKind::Eof; }

const Token &Parser::peek(std::size_t ahead) const {
  if (current_ + ahead >= tokens_->size()) {
    return eof_;
  }
  return (*tokens_)[current_ + ahead];
}

const Token &Parser::previous() const { return previous_; }

Token Parser::advance() {
  if (!is_at_end()) {
    previous_ = (*tokens_)[current_];
    current_ += 1;
    return previous_;
  }
  return eof_;
}

bool Parser::check(TokenKind kind) const { return peek().kind == kind; }

bool Parser::match(TokenKind kind) {
  if (check(kind)) {
    advance();
    return true;
  }
  return false;
}

bool Parser::expect(TokenKind kind, std::string_view what) {
  if (match(kind)) {
    return true;
  }
  set_error(std::format("expected {}", what));
  return false;
}

void Parser::set_error(std::string message) {
  errors_.push_back(ParseError{
      .filename = filename_,
      .location = peek().location,
      .message = std::move(message),
  });
}

void Parser::synchronize_item() {
  if (!is_at_end()) {
    advance();
  }
  while (!is_at_end()) {
    if (check(TokenKind::KwImport) || check(TokenKind::KwStruct) ||
        check(TokenKind::KwEnum) || check(TokenKind::KwFun)) {
      return;
    }
    advance();
  }
}

void Parser::synchronize_stmt() {
  while (!is_at_end()) {
    if (check(TokenKind::OpRCurl)) {
      return;
    }
    if (match(TokenKind::OpSemicolon)) {
      return;
    }
    advance();
  }
}

ParseResult Parser::parse() {
  ParseResult result;
  while (!is_at_end()) {
    std::size_t before = errors_.size();
    result.program.items.push_back(parse_item());
    if (errors_.size() > before) {
      synchronize_item();
    }
  }
  result.errors = std::move(errors_);
  return result;
}

Item Parser::parse_item() {
  if (check(TokenKind::KwImport)) {
    return parse_import();
  }
  if (check(TokenKind::KwStruct)) {
    return parse_struct();
  }
  if (check(TokenKind::KwEnum)) {
    return parse_enum();
  }
  if (check(TokenKind::KwFun)) {
    return parse_fun();
  }
  set_error("expected import, struct, enum, or fun");
  Import dummy;
  dummy.location = peek().location;
  return dummy;
}

Import Parser::parse_import() {
  Import item;
  item.location = peek().location;
  expect(TokenKind::KwImport, "'import'");
  if (!check(TokenKind::Identifier)) {
    set_error("expected identifier after import");
    return item;
  }
  item.path.push_back(advance().lexeme);
  while (match(TokenKind::OpPeriod)) {
    if (!check(TokenKind::Identifier)) {
      set_error("expected identifier after '.'");
      break;
    }
    item.path.push_back(advance().lexeme);
  }
  expect(TokenKind::OpSemicolon, "';'");
  return item;
}

StructDecl Parser::parse_struct() {
  StructDecl item;
  item.location = peek().location;
  expect(TokenKind::KwStruct, "'struct'");
  if (!check(TokenKind::Identifier)) {
    set_error("expected identifier after struct");
  } else {
    item.name = advance().lexeme;
  }
  expect(TokenKind::OpLCurl, "'{'");
  while (!check(TokenKind::OpRCurl) && !is_at_end()) {
    FieldDecl field;
    field.location = peek().location;
    if (!check(TokenKind::Identifier)) {
      set_error("expected field name");
      synchronize_stmt();
      continue;
    }
    field.name = advance().lexeme;
    expect(TokenKind::OpColon, "':'");
    field.type = parse_type();
    expect(TokenKind::OpSemicolon, "';'");
    item.fields.push_back(std::move(field));
  }
  expect(TokenKind::OpRCurl, "'}'");
  return item;
}

EnumDecl Parser::parse_enum() {
  EnumDecl item;
  item.location = peek().location;
  expect(TokenKind::KwEnum, "'enum'");
  if (!check(TokenKind::Identifier)) {
    set_error("expected identifier after enum");
  } else {
    item.name = advance().lexeme;
  }
  expect(TokenKind::OpLCurl, "'{'");
  while (!check(TokenKind::OpRCurl) && !is_at_end()) {
    if (!check(TokenKind::Identifier)) {
      set_error("expected variant name");
      break;
    }
    item.variants.push_back(advance().lexeme);
    if (!match(TokenKind::OpSemicolon)) {
      break;
    }
  }
  expect(TokenKind::OpRCurl, "'}'");
  return item;
}

FunDecl Parser::parse_fun() {
  FunDecl item;
  item.location = peek().location;
  expect(TokenKind::KwFun, "'fun'");
  if (!check(TokenKind::Identifier)) {
    set_error("expected identifier after fun");
  } else {
    item.name = advance().lexeme;
  }
  if (match(TokenKind::OpLParen)) {
    item.has_parens = true;
    if (!check(TokenKind::OpRParen)) {
      item.params.push_back(parse_param());
      while (match(TokenKind::OpComma)) {
        item.params.push_back(parse_param());
      }
    }
    expect(TokenKind::OpRParen, "')'");
  }
  if (match(TokenKind::OpArrow)) {
    item.return_type = parse_type();
  }
  item.body = parse_block();
  return item;
}

Param Parser::parse_param() {
  Param param;
  param.location = peek().location;
  if (!check(TokenKind::Identifier)) {
    set_error("expected parameter name");
  } else {
    param.name = advance().lexeme;
  }
  expect(TokenKind::OpColon, "':'");
  param.type = parse_type();
  return param;
}

Type Parser::parse_type() {
  Type type;
  type.location = peek().location;
  while (check(TokenKind::KwOpt) || check(TokenKind::KwRef)) {
    type.prefixes.push_back(advance().kind);
  }
  if (match(TokenKind::OpLSquare)) {
    type.kind = Type::Kind::Array;
    type.array_elem = std::make_unique<Type>(parse_type());
    expect(TokenKind::OpRSquare, "']'");
    return type;
  }
  if (is_primitive_type(peek().kind)) {
    type.kind = Type::Kind::Primitive;
    type.primitive = advance().kind;
    return type;
  }
  if (check(TokenKind::Identifier)) {
    type.kind = Type::Kind::Named;
    type.name = advance().lexeme;
    return type;
  }
  set_error("expected type");
  return type;
}

Block Parser::parse_block() {
  Block block;
  block.location = peek().location;
  expect(TokenKind::OpLCurl, "'{'");
  while (!check(TokenKind::OpRCurl) && !is_at_end()) {
    std::size_t before = errors_.size();
    block.items.push_back(parse_block_item());
    if (errors_.size() > before) {
      synchronize_stmt();
    }
  }
  expect(TokenKind::OpRCurl, "'}'");
  return block;
}

Stmt Parser::parse_block_item() {
  if (check(TokenKind::KwLet)) {
    return parse_let();
  }
  return parse_statement();
}

Stmt Parser::parse_let() {
  Stmt stmt;
  stmt.location = peek().location;
  Stmt::Let let;
  expect(TokenKind::KwLet, "'let'");
  let.mut = match(TokenKind::KwMut);
  if (!check(TokenKind::Identifier)) {
    set_error("expected identifier after let");
  } else {
    let.name = advance().lexeme;
  }
  if (match(TokenKind::OpColon)) {
    let.type = parse_type();
  }
  if (match(TokenKind::OpAssign)) {
    let.init = parse_expr();
  }
  expect(TokenKind::OpSemicolon, "';'");
  stmt.data = std::move(let);
  return stmt;
}

Stmt Parser::parse_statement() {
  if (check(TokenKind::KwIf)) {
    return parse_if();
  }
  if (check(TokenKind::KwLoop)) {
    return parse_loop();
  }
  if (check(TokenKind::KwMatch)) {
    return parse_match();
  }
  if (check(TokenKind::KwReturn)) {
    return parse_return();
  }

  Stmt stmt;
  stmt.location = peek().location;
  if (match(TokenKind::KwBreak)) {
    expect(TokenKind::OpSemicolon, "';'");
    stmt.data = Stmt::Break{};
    return stmt;
  }
  if (match(TokenKind::KwContinue)) {
    expect(TokenKind::OpSemicolon, "';'");
    stmt.data = Stmt::Continue{};
    return stmt;
  }
  if (check(TokenKind::OpLCurl)) {
    stmt.data = Stmt::Nested{std::make_unique<Block>(parse_block())};
    return stmt;
  }

  stmt.data = Stmt::ExprStmt{parse_expr()};
  expect(TokenKind::OpSemicolon, "';'");
  return stmt;
}

Stmt Parser::parse_if() {
  Stmt stmt;
  stmt.location = peek().location;
  expect(TokenKind::KwIf, "'if'");
  Stmt::If node;
  node.cond = parse_expr();
  node.then_block = std::make_unique<Block>(parse_block());
  while (check(TokenKind::Identifier) && peek().lexeme == "elif") {
    advance();
    Expr cond = parse_expr();
    auto block = std::make_unique<Block>(parse_block());
    node.elifs.emplace_back(std::move(cond), std::move(block));
  }
  if (match(TokenKind::KwElse)) {
    node.else_block = std::make_unique<Block>(parse_block());
  }
  stmt.data = std::move(node);
  return stmt;
}

Stmt Parser::parse_loop() {
  Stmt stmt;
  stmt.location = peek().location;
  expect(TokenKind::KwLoop, "'loop'");
  Stmt::Loop node;
  if (match(TokenKind::KwUntil)) {
    node.until = parse_expr();
  }
  node.body = std::make_unique<Block>(parse_block());
  stmt.data = std::move(node);
  return stmt;
}

Stmt Parser::parse_match() {
  Stmt stmt;
  stmt.location = peek().location;
  expect(TokenKind::KwMatch, "'match'");
  Stmt::Match node;
  node.expr = parse_expr();
  expect(TokenKind::OpLCurl, "'{'");
  while (!check(TokenKind::OpRCurl) && !is_at_end()) {
    Stmt::MatchArm arm;
    if (!check(TokenKind::Identifier)) {
      set_error("expected match arm name");
      break;
    }
    arm.name = advance().lexeme;
    arm.body = std::make_unique<Block>(parse_block());
    node.arms.push_back(std::move(arm));
  }
  expect(TokenKind::OpRCurl, "'}'");
  stmt.data = std::move(node);
  return stmt;
}

Stmt Parser::parse_return() {
  Stmt stmt;
  stmt.location = peek().location;
  expect(TokenKind::KwReturn, "'return'");
  Stmt::Return node;
  if (!check(TokenKind::OpSemicolon)) {
    node.expr = parse_expr();
  }
  expect(TokenKind::OpSemicolon, "';'");
  stmt.data = std::move(node);
  return stmt;
}

Expr Parser::parse_expr() { return parse_assign(); }

std::optional<BinOp> Parser::compound_assign() const {
  if (peek(1).kind != TokenKind::OpAssign) {
    return std::nullopt;
  }
  switch (peek().kind) {
  case TokenKind::OpAdd:
    return BinOp::AddAssign;
  case TokenKind::OpSub:
    return BinOp::SubAssign;
  case TokenKind::OpMul:
    return BinOp::MulAssign;
  case TokenKind::OpDiv:
    return BinOp::DivAssign;
  case TokenKind::OpMod:
    return BinOp::ModAssign;
  case TokenKind::OpAmp:
    return BinOp::BitAndAssign;
  case TokenKind::OpPipe:
    return BinOp::BitOrAssign;
  case TokenKind::OpCaret:
    return BinOp::BitXorAssign;
  case TokenKind::OpLShift:
    return BinOp::ShlAssign;
  case TokenKind::OpRShift:
    return BinOp::ShrAssign;
  default:
    return std::nullopt;
  }
}

Expr Parser::parse_assign() {
  Expr expr = parse_ternary();
  if (match(TokenKind::OpAssign)) {
    return make_binary(BinOp::Assign, std::move(expr), parse_assign());
  }
  if (auto op = compound_assign()) {
    advance();
    advance();
    return make_binary(*op, std::move(expr), parse_assign());
  }
  return expr;
}

Expr Parser::parse_ternary() {
  Expr cond = parse_or();
  if (!match(TokenKind::OpQuestion)) {
    return cond;
  }
  Expr then_expr = parse_expr();
  expect(TokenKind::OpColon, "':'");
  Expr else_expr = parse_ternary();
  Expr expr;
  expr.location = cond.location;
  expr.data = Expr::Ternary{
      std::make_unique<Expr>(std::move(cond)),
      std::make_unique<Expr>(std::move(then_expr)),
      std::make_unique<Expr>(std::move(else_expr)),
  };
  return expr;
}

Expr Parser::parse_or() {
  Expr expr = parse_and();
  while (match(TokenKind::OpOr)) {
    expr = make_binary(BinOp::Or, std::move(expr), parse_and());
  }
  return expr;
}

Expr Parser::parse_and() {
  Expr expr = parse_bit_or();
  while (match(TokenKind::OpAnd)) {
    expr = make_binary(BinOp::And, std::move(expr), parse_bit_or());
  }
  return expr;
}

Expr Parser::parse_bit_or() {
  Expr expr = parse_bit_xor();
  while (check(TokenKind::OpPipe) && !compound_assign()) {
    advance();
    expr = make_binary(BinOp::BitOr, std::move(expr), parse_bit_xor());
  }
  return expr;
}

Expr Parser::parse_bit_xor() {
  Expr expr = parse_bit_and();
  while (check(TokenKind::OpCaret) && !compound_assign()) {
    advance();
    expr = make_binary(BinOp::BitXor, std::move(expr), parse_bit_and());
  }
  return expr;
}

Expr Parser::parse_bit_and() {
  Expr expr = parse_equality();
  while (check(TokenKind::OpAmp) && !compound_assign()) {
    advance();
    expr = make_binary(BinOp::BitAnd, std::move(expr), parse_equality());
  }
  return expr;
}

Expr Parser::parse_equality() {
  Expr expr = parse_rel();
  while (check(TokenKind::OpEq) || check(TokenKind::OpNeq)) {
    BinOp op = peek().kind == TokenKind::OpEq ? BinOp::Eq : BinOp::Neq;
    advance();
    expr = make_binary(op, std::move(expr), parse_rel());
  }
  return expr;
}

Expr Parser::parse_rel() {
  Expr expr = parse_shift();
  while (check(TokenKind::OpLt) || check(TokenKind::OpGt) ||
         check(TokenKind::OpLeq) || check(TokenKind::OpGeq)) {
    BinOp op = BinOp::Lt;
    switch (peek().kind) {
    case TokenKind::OpLt:
      op = BinOp::Lt;
      break;
    case TokenKind::OpGt:
      op = BinOp::Gt;
      break;
    case TokenKind::OpLeq:
      op = BinOp::Leq;
      break;
    default:
      op = BinOp::Geq;
      break;
    }
    advance();
    expr = make_binary(op, std::move(expr), parse_shift());
  }
  return expr;
}

Expr Parser::parse_shift() {
  Expr expr = parse_add();
  while ((check(TokenKind::OpLShift) || check(TokenKind::OpRShift)) &&
         !compound_assign()) {
    BinOp op = peek().kind == TokenKind::OpLShift ? BinOp::Shl : BinOp::Shr;
    advance();
    expr = make_binary(op, std::move(expr), parse_add());
  }
  return expr;
}

Expr Parser::parse_add() {
  Expr expr = parse_mul();
  while ((check(TokenKind::OpAdd) || check(TokenKind::OpSub)) &&
         !compound_assign()) {
    BinOp op = peek().kind == TokenKind::OpAdd ? BinOp::Add : BinOp::Sub;
    advance();
    expr = make_binary(op, std::move(expr), parse_mul());
  }
  return expr;
}

Expr Parser::parse_mul() {
  Expr expr = parse_unary();
  while ((check(TokenKind::OpMul) || check(TokenKind::OpDiv) ||
          check(TokenKind::OpMod)) &&
         !compound_assign()) {
    BinOp op = BinOp::Mul;
    switch (peek().kind) {
    case TokenKind::OpMul:
      op = BinOp::Mul;
      break;
    case TokenKind::OpDiv:
      op = BinOp::Div;
      break;
    default:
      op = BinOp::Mod;
      break;
    }
    advance();
    expr = make_binary(op, std::move(expr), parse_unary());
  }
  return expr;
}

Expr Parser::parse_unary() {
  if (match(TokenKind::OpSub)) {
    return make_unary(UnOp::Neg, parse_unary(), previous().location);
  }
  if (match(TokenKind::OpNot)) {
    return make_unary(UnOp::Not, parse_unary(), previous().location);
  }
  if (match(TokenKind::OpTilde)) {
    return make_unary(UnOp::Tilde, parse_unary(), previous().location);
  }
  if (match(TokenKind::OpBacktick)) {
    return make_unary(UnOp::Backtick, parse_unary(), previous().location);
  }
  return parse_as();
}

Expr Parser::parse_as() {
  Expr expr = parse_postfix();
  while (check(TokenKind::Identifier) && peek().lexeme == "as") {
    advance();
    Type type = parse_type();
    Expr cast;
    cast.location = expr.location;
    cast.data =
        Expr::As{std::make_unique<Expr>(std::move(expr)), std::move(type)};
    expr = std::move(cast);
  }
  return expr;
}

bool Parser::can_juxtapose() const {
  switch (peek().kind) {
  case TokenKind::Identifier:
    return peek().lexeme != "as";
  case TokenKind::IntLiteral:
  case TokenKind::FloatLiteral:
  case TokenKind::StringLiteral:
  case TokenKind::KwTrue:
  case TokenKind::KwFalse:
  case TokenKind::KwNil:
  case TokenKind::OpLParen:
  case TokenKind::OpLSquare:
  case TokenKind::KwMut:
    return true;
  default:
    return false;
  }
}

Expr Parser::parse_postfix() {
  Expr expr = parse_postfix_core();
  if (!can_juxtapose()) {
    return expr;
  }
  std::vector<Expr> args;
  while (can_juxtapose()) {
    args.push_back(parse_postfix_core());
  }
  Expr call;
  call.location = expr.location;
  call.data = Expr::Call{
      std::make_unique<Expr>(std::move(expr)),
      std::move(args),
      true,
  };
  return call;
}

Expr Parser::parse_postfix_core() {
  Expr expr = parse_primary();
  for (;;) {
    if (match(TokenKind::OpPeriod)) {
      if (!check(TokenKind::Identifier)) {
        set_error("expected identifier after '.'");
        break;
      }
      Expr field;
      field.location = expr.location;
      field.data = Expr::Field{std::make_unique<Expr>(std::move(expr)),
                               advance().lexeme};
      expr = std::move(field);
    } else if (match(TokenKind::OpLSquare)) {
      Expr index;
      index.location = expr.location;
      index.data = Expr::Index{std::make_unique<Expr>(std::move(expr)),
                               std::make_unique<Expr>(parse_expr())};
      expect(TokenKind::OpRSquare, "']'");
      expr = std::move(index);
    } else if (match(TokenKind::OpLParen)) {
      Expr call;
      call.location = expr.location;
      call.data = Expr::Call{
          std::make_unique<Expr>(std::move(expr)),
          parse_arg_list(),
          false,
      };
      expect(TokenKind::OpRParen, "')'");
      expr = std::move(call);
    } else {
      break;
    }
  }
  return expr;
}

std::vector<Expr> Parser::parse_arg_list() {
  std::vector<Expr> args;
  if (check(TokenKind::OpRParen)) {
    return args;
  }
  args.push_back(parse_expr());
  while (match(TokenKind::OpComma)) {
    args.push_back(parse_expr());
  }
  return args;
}

std::vector<Expr> Parser::parse_comma_exprs() {
  std::vector<Expr> exprs;
  if (check(TokenKind::OpRCurl) || check(TokenKind::OpRSquare)) {
    return exprs;
  }
  exprs.push_back(parse_expr());
  while (match(TokenKind::OpComma)) {
    if (check(TokenKind::OpRCurl) || check(TokenKind::OpRSquare)) {
      break;
    }
    exprs.push_back(parse_expr());
  }
  return exprs;
}

Expr Parser::parse_primary() {
  if (check(TokenKind::Identifier) || check(TokenKind::IntLiteral) ||
      check(TokenKind::FloatLiteral) || check(TokenKind::StringLiteral) ||
      check(TokenKind::KwTrue) || check(TokenKind::KwFalse) ||
      check(TokenKind::KwNil)) {
    return make_literal(advance());
  }
  if (match(TokenKind::OpLParen)) {
    Expr expr = parse_expr();
    expect(TokenKind::OpRParen, "')'");
    return expr;
  }
  if (match(TokenKind::OpLSquare)) {
    Expr expr;
    expr.location = previous().location;
    expr.data = Expr::ArrayLit{parse_comma_exprs()};
    expect(TokenKind::OpRSquare, "']'");
    return expr;
  }
  if (match(TokenKind::KwMut)) {
    Expr expr;
    expr.location = previous().location;
    Expr::StructLit lit;
    if (!check(TokenKind::Identifier)) {
      set_error("expected identifier after mut");
    } else {
      lit.name = advance().lexeme;
    }
    expect(TokenKind::OpLCurl, "'{'");
    lit.fields = parse_comma_exprs();
    expect(TokenKind::OpRCurl, "'}'");
    expr.data = std::move(lit);
    return expr;
  }
  set_error("expected expression");
  return make_literal(peek());
}

void print_parse_errors(const std::vector<ParseError> &errors) {
  for (const auto &error : errors) {
    std::cerr << colours::kRed << error.format() << colours::kReset << "\n";
  }
}

} // namespace xiaoyu
