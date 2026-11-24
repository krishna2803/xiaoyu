// the parser. an error puts it in panic mode until the next statement or
// item so one mistake gives one error

#include "parser/parser.hh"

#include <format>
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

constexpr bool is_literal(TokenKind kind) {
  switch (kind) {
  case TokenKind::IntLiteral:
  case TokenKind::FloatLiteral:
  case TokenKind::StringLiteral:
  case TokenKind::CharLiteral:
  case TokenKind::KwTrue:
  case TokenKind::KwFalse:
  case TokenKind::KwNil:
    return true;
  default:
    return false;
  }
}

std::unique_ptr<Expr> boxed(Expr expr) {
  return std::make_unique<Expr>(std::move(expr));
}

Expr make_binary(BinOp op, Expr left, Expr right) {
  Expr expr;
  expr.location = left.location;
  expr.data = Expr::Binary{op, boxed(std::move(left)), boxed(std::move(right))};
  return expr;
}

Expr make_unary(UnOp op, Expr operand, SourceLocation location) {
  Expr expr;
  expr.location = location;
  expr.data = Expr::Unary{op, boxed(std::move(operand))};
  return expr;
}

} // namespace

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

Token Parser::advance() {
  if (is_at_end()) {
    return eof_;
  }
  return (*tokens_)[current_++];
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

bool Parser::at_item_start() const {
  switch (peek().kind) {
  case TokenKind::KwImport:
  case TokenKind::KwStruct:
  case TokenKind::KwEnum:
    return true;
  case TokenKind::KwFun:
    return peek(1).kind == TokenKind::Identifier;
  default:
    return false;
  }
}

void Parser::set_error(std::string message) {
  if (panic_) {
    return;
  }
  panic_ = true;
  errors_.push_back(Diagnostic{
      .filename = filename_,
      .location = peek().location,
      .message = std::move(message),
  });
}

void Parser::synchronize_item() {
  panic_ = false;
  while (!is_at_end() && !at_item_start()) {
    advance();
  }
}

void Parser::end_statement() {
  if (match(TokenKind::OpSemicolon)) {
    panic_ = false;
    return;
  }
  set_error("expected ';'");
}

void Parser::synchronize_stmt() {
  panic_ = false;
  std::size_t depth = 0;
  while (!is_at_end() && !at_item_start()) {
    if (depth == 0 && check(TokenKind::OpRCurl)) {
      return;
    }
    if (match(TokenKind::OpLCurl)) {
      ++depth;
    } else if (match(TokenKind::OpRCurl)) {
      --depth;
    } else if (match(TokenKind::OpSemicolon)) {
      if (depth == 0) {
        return;
      }
    } else {
      advance();
    }
  }
}

ParseResult Parser::parse() {
  ParseResult result;
  while (!is_at_end()) {
    if (auto item = parse_item()) {
      result.program.items.push_back(std::move(*item));
    }
    if (panic_) {
      synchronize_item();
    }
  }
  result.errors = std::move(errors_);
  return result;
}

std::optional<Item> Parser::parse_item() {
  switch (peek().kind) {
  case TokenKind::KwImport:
    return parse_import();
  case TokenKind::KwStruct:
    return parse_struct();
  case TokenKind::KwEnum:
    return parse_enum();
  case TokenKind::KwFun:
    return parse_fun();
  default:
    set_error("expected import, struct, enum, or fun");
    return std::nullopt;
  }
}

Import Parser::parse_import() {
  Import item;
  item.location = advance().location;
  do {
    if (!check(TokenKind::Identifier)) {
      set_error("expected module name");
      return item;
    }
    item.path.push_back(advance().lexeme);
  } while (match(TokenKind::OpPeriod));
  expect(TokenKind::OpSemicolon, "';'");
  return item;
}

// struct name { field: type; ... }
StructDecl Parser::parse_struct() {
  StructDecl item;
  item.location = advance().location;
  if (!check(TokenKind::Identifier)) {
    set_error("expected struct name");
    return item;
  }
  item.name = advance().lexeme;
  if (!expect(TokenKind::OpLCurl, "'{'")) {
    return item;
  }
  while (!check(TokenKind::OpRCurl) && !is_at_end() && !at_item_start()) {
    FieldDecl field;
    field.location = peek().location;
    if (!check(TokenKind::Identifier)) {
      set_error("expected field name");
    } else {
      field.name = advance().lexeme;
      if (expect(TokenKind::OpColon, "':'")) {
        field.type = parse_type();
        end_statement();
      }
    }
    if (panic_) {
      synchronize_stmt();
      continue;
    }
    item.fields.push_back(std::move(field));
  }
  expect(TokenKind::OpRCurl, "'}'");
  return item;
}

EnumDecl Parser::parse_enum() {
  EnumDecl item;
  item.location = advance().location;
  if (!check(TokenKind::Identifier)) {
    set_error("expected enum name");
    return item;
  }
  item.name = advance().lexeme;
  if (!expect(TokenKind::OpLCurl, "'{'")) {
    return item;
  }
  while (check(TokenKind::Identifier)) {
    Token variant = advance();
    item.variants.push_back(EnumVariant{variant.lexeme, variant.location});
    if (!match(TokenKind::OpSemicolon)) {
      break;
    }
  }
  expect(TokenKind::OpRCurl, "'}'");
  return item;
}

FunDecl Parser::parse_fun() {
  FunDecl item;
  item.location = advance().location;
  if (!check(TokenKind::Identifier)) {
    set_error("expected function name");
    return item;
  }
  item.name = advance().lexeme;
  if (check(TokenKind::OpLParen)) {
    parse_params(item);
  }
  if (match(TokenKind::OpArrow)) {
    item.return_type = parse_type();
  }
  item.body = parse_block();
  return item;
}

void Parser::parse_params(FunDecl &fun) {
  fun.has_parens = expect(TokenKind::OpLParen, "'('");
  if (!fun.has_parens) {
    return;
  }
  if (!check(TokenKind::OpRParen)) {
    do {
      fun.params.push_back(parse_param());
    } while (match(TokenKind::OpComma));
  }
  expect(TokenKind::OpRParen, "')'");
}

Param Parser::parse_param() {
  Param param;
  param.var.mut = match(TokenKind::KwMut);
  param.var.location = peek().location;
  if (!check(TokenKind::Identifier)) {
    set_error("expected parameter name");
    return param;
  }
  param.var.name = advance().lexeme;
  if (expect(TokenKind::OpColon, "':'")) {
    param.type = parse_type();
  }
  return param;
}

// a type: names, arrays, ref, opt ref and fun types
TypeExpr Parser::parse_type() {
  TypeExpr type;
  type.location = peek().location;
  while (check(TokenKind::KwOpt) || check(TokenKind::KwRef)) {
    type.prefixes.push_back(advance().kind);
  }

  if (is_primitive_type(peek().kind)) {
    type.kind = TypeExpr::Kind::Primitive;
    type.primitive = advance().kind;
    return type;
  }
  if (check(TokenKind::Identifier)) {
    type.kind = TypeExpr::Kind::Named;
    type.name = advance().lexeme;
    return type;
  }
  if (match(TokenKind::OpLSquare)) {
    type.kind = TypeExpr::Kind::Array;
    type.element = std::make_unique<TypeExpr>(parse_type());
    if (match(TokenKind::OpSemicolon)) {
      if (!check(TokenKind::IntLiteral)) {
        set_error("expected array length");
        return type;
      }
      type.length = advance();
    }
    expect(TokenKind::OpRSquare, "']'");
    return type;
  }
  if (match(TokenKind::KwFun)) {
    type.kind = TypeExpr::Kind::Fun;
    if (!expect(TokenKind::OpLParen, "'('")) {
      return type;
    }
    if (!check(TokenKind::OpRParen)) {
      do {
        type.params.push_back(parse_type());
      } while (match(TokenKind::OpComma));
    }
    expect(TokenKind::OpRParen, "')'");
    if (match(TokenKind::OpArrow)) {
      type.result = std::make_unique<TypeExpr>(parse_type());
    }
    return type;
  }
  set_error("expected type");
  return type;
}

Block Parser::parse_block() {
  Block block;
  block.location = peek().location;
  if (!expect(TokenKind::OpLCurl, "'{'")) {
    return block;
  }
  while (!check(TokenKind::OpRCurl) && !is_at_end() && !at_item_start()) {
    block.items.push_back(parse_block_item());
    if (panic_) {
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
  stmt.location = advance().location;
  Stmt::Let let;
  let.var.mut = match(TokenKind::KwMut);
  let.var.location = peek().location;
  if (!check(TokenKind::Identifier)) {
    set_error("expected variable name");
    stmt.data = std::move(let);
    return stmt;
  }
  let.var.name = advance().lexeme;
  if (match(TokenKind::OpColon)) {
    let.type = parse_type();
  }
  if (match(TokenKind::OpAssign)) {
    let.init = parse_expr();
  }
  end_statement();
  stmt.data = std::move(let);
  return stmt;
}

// one statement, chosen by its first token
Stmt Parser::parse_statement() {
  switch (peek().kind) {
  case TokenKind::KwIf:
    return parse_if();
  case TokenKind::KwLoop:
    return parse_loop();
  case TokenKind::KwMatch:
    return parse_match();
  case TokenKind::KwReturn:
    return parse_return();
  case TokenKind::KwFree:
    return parse_free();
  default:
    break;
  }

  Stmt stmt;
  stmt.location = peek().location;
  if (match(TokenKind::KwBreak)) {
    end_statement();
    stmt.data = Stmt::Break{};
    return stmt;
  }
  if (match(TokenKind::KwContinue)) {
    end_statement();
    stmt.data = Stmt::Continue{};
    return stmt;
  }
  if (check(TokenKind::OpLCurl)) {
    stmt.data = Stmt::Nested{std::make_unique<Block>(parse_block())};
    return stmt;
  }

  stmt.data = Stmt::ExprStmt{parse_expr()};
  end_statement();
  return stmt;
}

Stmt Parser::parse_if() {
  Stmt stmt;
  stmt.location = advance().location;
  Stmt::If node;
  node.cond = parse_expr();
  node.then_block = std::make_unique<Block>(parse_block());
  while (check(TokenKind::Identifier) && peek().lexeme == "elif") {
    advance();
    Expr cond = parse_expr();
    node.elifs.push_back(Stmt::ElseIf{
        std::move(cond),
        std::make_unique<Block>(parse_block()),
    });
  }
  if (match(TokenKind::KwElse)) {
    node.else_block = std::make_unique<Block>(parse_block());
  }
  stmt.data = std::move(node);
  return stmt;
}

Stmt Parser::parse_loop() {
  Stmt stmt;
  stmt.location = advance().location;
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
  stmt.location = advance().location;
  Stmt::Match node;
  node.scrutinee = parse_expr();
  if (!expect(TokenKind::OpLCurl, "'{'")) {
    stmt.data = std::move(node);
    return stmt;
  }
  while (!check(TokenKind::OpRCurl) && !is_at_end() && !at_item_start()) {
    if (!check(TokenKind::Identifier) && !check(TokenKind::IntLiteral) &&
        !check(TokenKind::CharLiteral)) {
      set_error("expected match arm pattern");
      break;
    }
    Stmt::MatchArm arm;
    arm.pattern = advance();
    arm.body = std::make_unique<Block>(parse_block());
    node.arms.push_back(std::move(arm));
  }
  expect(TokenKind::OpRCurl, "'}'");
  stmt.data = std::move(node);
  return stmt;
}

Stmt Parser::parse_return() {
  Stmt stmt;
  stmt.location = advance().location;
  Stmt::Return node;
  if (!check(TokenKind::OpSemicolon)) {
    node.value = parse_expr();
  }
  end_statement();
  stmt.data = std::move(node);
  return stmt;
}

Stmt Parser::parse_free() {
  Stmt stmt;
  stmt.location = advance().location;
  stmt.data = Stmt::Free{parse_expr()};
  end_statement();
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
      boxed(std::move(cond)),
      boxed(std::move(then_expr)),
      boxed(std::move(else_expr)),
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
    BinOp op = advance().kind == TokenKind::OpEq ? BinOp::Eq : BinOp::Neq;
    expr = make_binary(op, std::move(expr), parse_rel());
  }
  return expr;
}

Expr Parser::parse_rel() {
  Expr expr = parse_shift();
  for (;;) {
    BinOp op;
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
    case TokenKind::OpGeq:
      op = BinOp::Geq;
      break;
    default:
      return expr;
    }
    advance();
    expr = make_binary(op, std::move(expr), parse_shift());
  }
}

Expr Parser::parse_shift() {
  Expr expr = parse_add();
  while ((check(TokenKind::OpLShift) || check(TokenKind::OpRShift)) &&
         !compound_assign()) {
    BinOp op = advance().kind == TokenKind::OpLShift ? BinOp::Shl : BinOp::Shr;
    expr = make_binary(op, std::move(expr), parse_add());
  }
  return expr;
}

bool Parser::reject_increment() {
  TokenKind kind = peek().kind;
  if ((kind != TokenKind::OpAdd && kind != TokenKind::OpSub) ||
      peek(1).kind != kind || peek(1).space_before) {
    return false;
  }
  set_error(kind == TokenKind::OpAdd ? "'++' is not supported; use '+= 1'"
                                     : "'--' is not supported; use '-= 1'");
  advance();
  advance();
  return true;
}

Expr Parser::parse_add() {
  Expr expr = parse_mul();
  while ((check(TokenKind::OpAdd) || check(TokenKind::OpSub)) &&
         !compound_assign()) {
    if (reject_increment()) {
      return expr;
    }
    BinOp op = advance().kind == TokenKind::OpAdd ? BinOp::Add : BinOp::Sub;
    expr = make_binary(op, std::move(expr), parse_mul());
  }
  return expr;
}

Expr Parser::parse_mul() {
  Expr expr = parse_as();
  for (;;) {
    if (compound_assign()) {
      return expr;
    }
    BinOp op;
    switch (peek().kind) {
    case TokenKind::OpMul:
      op = BinOp::Mul;
      break;
    case TokenKind::OpDiv:
      op = BinOp::Div;
      break;
    case TokenKind::OpMod:
      op = BinOp::Mod;
      break;
    default:
      return expr;
    }
    advance();
    expr = make_binary(op, std::move(expr), parse_as());
  }
}

Expr Parser::parse_as() {
  Expr expr = parse_unary();
  while (check(TokenKind::Identifier) && peek().lexeme == "as") {
    advance();
    Expr cast;
    cast.location = expr.location;
    TypeExpr type = parse_type();
    cast.data = Expr::As{boxed(std::move(expr)), std::move(type)};
    expr = std::move(cast);
  }
  return expr;
}

Expr Parser::parse_unary() {
  if (reject_increment()) {
    return parse_unary();
  }
  UnOp op;
  switch (peek().kind) {
  case TokenKind::OpSub:
    op = UnOp::Neg;
    break;
  case TokenKind::OpNot:
    op = UnOp::Not;
    break;
  case TokenKind::OpTilde:
    op = UnOp::BitNot;
    break;
  case TokenKind::OpBacktick:
    op = UnOp::Backtick;
    break;
  case TokenKind::OpAmp:
    op = UnOp::AddressOf;
    break;
  case TokenKind::OpMul:
    op = UnOp::Deref;
    break;
  default:
    return parse_postfix();
  }
  SourceLocation location = advance().location;
  return make_unary(op, parse_unary(), location);
}

bool Parser::can_juxtapose() const {
  const Token &token = peek();
  if (is_literal(token.kind)) {
    return true;
  }
  switch (token.kind) {
  case TokenKind::Identifier:
    return token.lexeme != "as";
  case TokenKind::OpLParen:
    return token.space_before;
  case TokenKind::KwMut:
  case TokenKind::KwNew:
    return true;
  case TokenKind::KwFun:
    return peek(1).kind == TokenKind::OpLParen;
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
      .callee = boxed(std::move(expr)),
      .args = std::move(args),
      .juxtaposition = true,
      .builtin = std::nullopt,
  };
  return call;
}

// calls, indexing and field access after a primary
Expr Parser::parse_postfix_core() {
  Expr expr = parse_primary();
  for (;;) {
    SourceLocation location = expr.location;
    if (match(TokenKind::OpPeriod)) {
      if (!check(TokenKind::Identifier)) {
        set_error("expected field name after '.'");
        return expr;
      }
      Expr field;
      field.location = location;
      field.data = Expr::Field{
          .base = boxed(std::move(expr)),
          .name = advance().lexeme,
      };
      expr = std::move(field);
    } else if (match(TokenKind::OpLSquare)) {
      Expr index;
      index.location = location;
      Expr subscript = parse_expr();
      index.data =
          Expr::Index{boxed(std::move(expr)), boxed(std::move(subscript))};
      expect(TokenKind::OpRSquare, "']'");
      expr = std::move(index);
    } else if (check(TokenKind::OpLParen) && !peek().space_before) {
      advance();
      Expr call;
      call.location = location;
      std::vector<Expr> args = parse_arg_list();
      call.data = Expr::Call{
          .callee = boxed(std::move(expr)),
          .args = std::move(args),
          .juxtaposition = false,
          .builtin = std::nullopt,
      };
      expect(TokenKind::OpRParen, "')'");
      expr = std::move(call);
    } else {
      return expr;
    }
  }
}

std::vector<Expr> Parser::parse_arg_list() {
  std::vector<Expr> args;
  if (check(TokenKind::OpRParen)) {
    return args;
  }
  do {
    args.push_back(parse_expr());
  } while (match(TokenKind::OpComma));
  return args;
}

std::vector<Expr> Parser::parse_comma_exprs(TokenKind close) {
  std::vector<Expr> exprs;
  while (!check(close) && !is_at_end()) {
    exprs.push_back(parse_expr());
    if (!match(TokenKind::OpComma)) {
      break;
    }
  }
  return exprs;
}

// literals, names, parentheses, struct and array literals, new, lambdas
Expr Parser::parse_primary() {
  Expr expr;
  expr.location = peek().location;

  if (is_literal(peek().kind)) {
    Expr::Literal literal;
    literal.token = advance();
    expr.data = std::move(literal);
    return expr;
  }
  if (check(TokenKind::Identifier)) {
    Expr::Name name;
    name.name = advance().lexeme;
    expr.data = std::move(name);
    return expr;
  }
  if (match(TokenKind::OpLParen)) {
    Expr inner = parse_expr();
    expect(TokenKind::OpRParen, "')'");
    return inner;
  }
  if (match(TokenKind::OpLSquare)) {
    expr.data = Expr::ArrayLit{parse_comma_exprs(TokenKind::OpRSquare)};
    expect(TokenKind::OpRSquare, "']'");
    return expr;
  }
  if (match(TokenKind::KwMut)) {
    Expr::StructLit lit;
    if (!check(TokenKind::Identifier)) {
      set_error("expected struct name after 'mut'");
      return expr;
    }
    lit.name = advance().lexeme;
    if (expect(TokenKind::OpLCurl, "'{'")) {
      lit.fields = parse_comma_exprs(TokenKind::OpRCurl);
      expect(TokenKind::OpRCurl, "'}'");
    }
    expr.data = std::move(lit);
    return expr;
  }
  if (check(TokenKind::KwNew)) {
    return parse_new();
  }
  if (check(TokenKind::KwFun)) {
    return parse_lambda();
  }
  set_error("expected expression");
  return expr;
}

Expr Parser::parse_new() {
  Expr expr;
  expr.location = advance().location;
  Expr::New node;
  if (match(TokenKind::OpLSquare)) {
    node.type = parse_type();
    if (expect(TokenKind::OpSemicolon, "';'")) {
      node.count = boxed(parse_expr());
      expect(TokenKind::OpRSquare, "']'");
    }
    expr.data = std::move(node);
    return expr;
  }
  node.type = parse_type();
  if (match(TokenKind::OpLCurl)) {
    node.has_fields = true;
    node.fields = parse_comma_exprs(TokenKind::OpRCurl);
    expect(TokenKind::OpRCurl, "'}'");
  }
  expr.data = std::move(node);
  return expr;
}

Expr Parser::parse_lambda() {
  Expr expr;
  expr.location = peek().location;
  auto fun = std::make_unique<FunDecl>();
  fun->location = advance().location;
  parse_params(*fun);
  if (match(TokenKind::OpArrow)) {
    fun->return_type = parse_type();
  }
  fun->body = parse_block();
  expr.data = Expr::Lambda{std::move(fun)};
  return expr;
}

} // namespace xiaoyu
